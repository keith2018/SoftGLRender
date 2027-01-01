# Viewer 模型、材质数据结构与 Backend 生命周期重构方案

## 1. 重构目标

延续“实现精简、边界清晰、适合初学者学习”的原则，彻底解决当前 Viewer 层中 **CPU 资产数据与 GPU 渲染状态强耦合**、**运行时切换 Backend 不释放旧资源**、**材质/贴图重复上传显存膨胀** 以及若干内存安全与渲染逻辑 Bug。

重构完成后达到以下效果：
1. **CPU 资产与 GPU 资源彻底解耦**：`Model`、`MeshData`、`Material`、`DemoScene` 不包含任何 `Render/` GPU 句柄，完全只读、后端无关，彻底移除 `resetStates()` / `resetAllModelStates()`。
2. **资源共享与自动回收**：按 Assimp `mMaterialIndex` 共享 `Material`，在 `Viewer` 内按纹理键去重 GPU `Texture`；切换模型、天空盒、Mipmap 或关闭 FXAA 时自动释放旧 GPU 资源。
3. **干净的 Backend 切换与 RAII**：`ViewerManager` 仅持有当前活跃的一个 `Viewer`；切换 Backend 时同步并完整 `destroy()` 旧 `Viewer`（含旧 `Renderer` 及所有显存/外部互操作资源），再创建新 `Viewer`。各 `Viewer` 子类析构函数遵守 RAII。
4. **修复已发现的内存安全与逻辑 Bug**：消除 `ModelVertexes` 裸指针悬垂、`preloadTextureFiles` 线程捕获循环引用 UB、`loadTextureFile` 解锁后返回引用、`drawModelNodes` 视锥剔除误用 `return`、失败路径缓存污染与空指针风险。

---

## 2. 核心架构分层

```text
+-------------------------------------------------------------------+
|  CPU Asset Layer (后端无关，可被任意 Backend 只读消费)             |
|  - TextureData (CPU RGBA Buffer + WrapMode)                       |
|  - Material    (材质参数 + map<MaterialTexType, TextureData>)      |
|  - MeshData    (顶点/索引/AABB/material/vertexVersion + 唯一ID)    |
|  - Model       (rootNode + materials 共享表 + rootAABB + 唯一ID)   |
|  - DemoScene   (model + worldAxis + pointLight + floor + skybox)  |
+-------------------------------------------------------------------+
                                 | (const 读取 / ID 索引)
                                 v
+-------------------------------------------------------------------+
|  Viewer GPU Resource Layer (与单个 Renderer 严格同生共死)          |
|  - SceneStaticCache : worldAxis / pointLight / floor / skybox VAO |
|  - ModelGpuCache    : 随 activeModelId / mipmaps 切换自动清空      |
|      * vaoCache_      (meshId -> {vao, vertexVersion})            |
|      * textureCache_  (TextureCacheKey -> shared_ptr<Texture>)    |
|      * materialCache_ (MaterialCacheKey -> MaterialRenderState)   |
|  - SkyboxGpuCache   : 随 activeSkyboxMatId 切换自动清空            |
|      * texEnv / texIrradiance / texPrefilter / iblReady           |
|  - Shader / Pipeline Cache : 强类型 Key + operator==               |
+-------------------------------------------------------------------+
                                 |
                                 v
+-------------------------------------------------------------------+
|  ViewerManager (单活 Backend 管理)                                 |
|  - 仅持有一个 activeViewer_ (unique_ptr<Viewer>)                   |
|  - 切换 Backend: glFinish() -> activeViewer_->destroy() -> 新建    |
|  - 窗口 Resize: 透传 activeViewer_->resize(w, h) + 更新相机        |
+-------------------------------------------------------------------+
```

---

## 3. 分步实施计划

### Step 1：重构 `Material.h/.cpp` 与 `Model.h`（纯 CPU 资产层）
- `Material`：
  - 移除 `textures`、`shaderDefines`、`materialObj`、`resetStates()` 与 `SkyboxMaterial` 派生类。
  - 使用强类型 `std::map<MaterialTexType, TextureData> textureData`。
  - 增加线程安全单调唯一 `int id`（拷贝时分配新 ID，避免不同材质碰撞和地址复用 ABA 问题）。
- `Model.h`：
  - 合并 `ModelVertexes`、`ModelBase`、`ModelPoints`、`ModelLines`、`ModelMesh` 为单一清晰的 `MeshData`。
  - 移除 `ModelVertexes : VertexArray` 继承与 `InitVertexes()` 裸指针缓存，改为 `VertexArray makeVertexArray() const` 按需构造临时视图。
  - 引入 `uint64_t vertexVersion` 与 `markVertexesDirty()`，用于动态顶点（如移动点光源）通知任意后端按需刷新 VAO。
  - `Model` 增加 `std::vector<std::shared_ptr<Material>> materials` 共享材质表和唯一 `int id`。
  - `DemoScene` 移除 `resetStates()`。

### Step 2：重构 `ModelLoader.h/.cpp`
- 按 `ai_mesh->mMaterialIndex` 在 `Model::materials` 中一次性解析并共享 `Material`。
- 移除 `resetAllModelStates()` 与 `skyboxMaterialCache_` 的 `SkyboxMaterial` 类型（改为 `std::shared_ptr<Material>`）。
- 修复 `loadModel()` 失败时污染 `modelCache_` 的 Bug，以及 Windows 反斜杠 `resourcePath` 解析。
- 修复 `loadSkybox()` 贴图加载失败空指针解引用。
- 修复 `preloadTextureFiles()` Lambda `[&]` 捕获循环变量 `path` 的 Data Race/UB 与 `hardware_concurrency() == 0` 防护。
- 修复 `loadTextureFile()` 手动锁和解锁后拷贝引用可能因 rehash 失效的隐患。
- 修复 `adjustModelCenter()` 包围盒退化除以 0 问题。

### Step 3：简化 `QuadFilter` 与 `IBLGenerator`（`Environment`）
- 移除内部伪造的 `ModelMesh` + `Material` + `MaterialObject` 包装，直接持有 `vao`、`shaderProgram`、`shaderResources`、`pipelineStates`。
- 使用 `MeshData::makeVertexArray()` 创建 VAO。
- `IBLGenerator` 失败路径保证清理 `contextCache_`，避免失败残留 GPU 资源。

### Step 4：重构 `Viewer`、`ViewerSoftware`、`ViewerOpenGL`、`ViewerVulkan`、`ViewerManager`
- `Viewer`：
  - 内部建立 `ModelGpuCache`、`SkyboxGpuCache`、`StaticGpuCache`，实现贴图/材质去重、切模型/切天空盒/切 Mipmap/关 FXAA 时自动释放旧 GPU 资源。
  - `programCache_` 与 `pipelineCache_` 改用强类型 Key + `operator==`。
  - 支持 `resize(int width, int height)` 重建尺寸相关 RenderTarget。
  - 修复 `drawModelNodes()` 视锥剔除 `return` -> `continue`。
  - 修复 `setupScene()` / `drawScene()` / `initSkyboxIBL()` / `setupMaterial()` 空指针与失败路径，移除 `static` UBO 局部变量。
  - 暴露只读 `getGpuCacheStats()` 供诊断与单元测试验证。
- `ViewerOpenGL` / `ViewerVulkan` / `ViewerSoftware`：
  - `ViewerOpenGL` 延迟创建 `fbo_in_`/`fbo_out_` 并在 `destroy()` 和析构函数中释放。
  - `ViewerVulkan` 在重建/切换 MSAA/销毁 `texColorMain_` 前先 `glFinish()` 并释放 `interopOutTex_`，并在无 interop 的 MSAA 切换时保证 `waitRenderIdle()`；析构函数遵循 RAII。
- `ViewerManager`：
  - 改为单活 `std::unique_ptr<Viewer> viewer_`，切换 Backend 时同步销毁旧 Backend 再创建新 Backend。
  - `updateSize()` 同步更新相机投影与 `viewer_->resize()`。

### Step 5：适配与扩充测试套件
- 更新 `tests/test_viewer_core.cpp`、`tests/test_render_functional.cpp`、`tests/test_render_cli.cpp`、`tests/OffscreenViewer.h`。
- 新增细粒度单元测试与多后端运行时切换回归测试：
  - `MeshData` 拷贝/移动后 `makeVertexArray()` 无悬垂指针与 `vertexVersion` 脏更新验证。
  - `ModelLoader` 材质共享、失败不污染缓存、多线程预加载安全测试。
  - `Viewer` GPU 贴图/材质去重、切模型/切天空盒/切 Mipmap/关 FXAA 资源自动释放验证。
  - 视锥剔除不误删同节点其他 Mesh 及子节点回归测试。
  - 运行时跨 Backend 连续切换（Software ↔ OpenGL ↔ Vulkan，含 MSAA/FXAA/Skybox+IBL/ShadowMap）稳定性与画面一致性测试。
