# SoftGLRender

[![CMake MacOS](https://github.com/keith2018/SoftGLRender/actions/workflows/cmake_macos.yml/badge.svg)](https://github.com/keith2018/SoftGLRender/actions/workflows/cmake_macos.yml)
[![CMake Windows](https://github.com/keith2018/SoftGLRender/actions/workflows/cmake_windows.yml/badge.svg)](https://github.com/keith2018/SoftGLRender/actions/workflows/cmake_windows.yml)
[![CMake Linux](https://github.com/keith2018/SoftGLRender/actions/workflows/cmake_linux.yml/badge.svg)](https://github.com/keith2018/SoftGLRender/actions/workflows/cmake_linux.yml)

Tiny C++ software renderer/rasterizer that implements the main steps of the GPU rendering pipeline, including point,
line and polygon rasterization, texture mapping, depth testing, color blending, etc., and emulates vertex shaders and
fragment shaders using C++. 3D models (GLTF/OBJ) are loaded
by [Assimp](https://github.com/assimp/assimp), and [GLM](https://github.com/g-truc/glm) is used as the math library.
The project also provides clean OpenGL and Vulkan renderer implementations sharing a unified RHI abstraction, allowing
real-time switching between Software, OpenGL, and Vulkan backends while running.

The purpose of this project is to provide a clear, minimal, and well-tested starting point for developers who want to
learn modern graphics programming.

## Examples

|                               |                                |
|-------------------------------|--------------------------------|
| ![](screenshot/boombox.png)   | ![](screenshot/robot.png)      |
| ![](screenshot/helmet.png)    | ![](screenshot/glasstable.png) |
| ![](screenshot/brickwall.png) | ![](screenshot/cube.png)       |

## Features

### Software Renderer

#### Pipeline

- Vertex shading & clip-space `[0, w]` frustum clipping (line & triangle)
- Perspective-correct barycentric interpolation
- Orientation-independent Top-Left fill rule & back/front face culling
- Point / Line / Triangle rasterization (with per-vertex `pointSize`)
- Fragment shading with `discard` and screen-space derivatives (`dFdx` / `dFdy`)
- Depth test, Early-Z test, Reverse-Z, and Alpha blending
- MSAA 4x with resolve on `endRenderPass()`

#### Texture Mapping

- Mipmap generation and sampling (`Lod`, `Bias`, `Offset`)
- Independent `wrapS`/`wrapT`/`wrapR` and `filterMag`/`filterMin` modes
- Image storage tiling and swizzling
    - Linear: pixel values stored row by row
    - Tiled: 4x4 block-based storage for cache-friendly sampling
    - Morton: Z-order curve block storage

#### Optimization

- Tile-based multi-threaded rasterization with lock-free `ThreadPool::parallelFor`
- SIMD (AVX2 / NEON) acceleration for barycentric coordinates, varying interpolation, 2x2 quad texture sampling, mipmap
  downsampling, and 3x3 PCF shadows

### OpenGL & Vulkan Backends

- **OpenGL 3.3 Core**: Deferred state binding with state-diff caching, `glBufferSubData` fast paths, unified
  `Texture::readPixels()` with MSAA resolve blit, and lightweight GLSL 450 -> 330 preprocessing.
- **Vulkan**: Double-buffered `FrameContext` (`kMaxFramesInFlight = 2`) with per-frame `VkCommandPool`, linear
  `UniformArena`, and dynamically growing `DescriptorAllocator`; VMA memory management; per-subresource image layout
  tracking; strong-typed RenderPass/Framebuffer/Pipeline cache keys; and optional Vulkan-OpenGL external memory &
  semaphore interop.

### Viewer

- Clean separation between **backend-agnostic CPU assets** (`Model`, `MeshData`, `Material`, `DemoScene`) and
  **Viewer-owned GPU caches** (shared textures/materials, automatic cache eviction on model/skybox/AA changes, and
  single-active-backend runtime switching with full RAII cleanup)
- Config panel based on `imgui`
- Orbit camera controller
- Blinn-Phong shading & PBR + IBL shading
- Skybox cubemap & equirectangular conversion
- Shadow mapping (Normal-Z & Reverse-Z)
- Anti-aliasing: MSAA 4x & FXAA
- RenderDoc in-application frame capture

## Renderer Abstraction

All three backends (Software / OpenGL / Vulkan) implement a minimal, unified `Renderer` interface
([src/Render/Renderer.h](src/Render/Renderer.h)), with explicit capability reporting (`RendererCaps`), unified frame
lifecycle (`beginFrame()` / `endFrame()`), deferred binding on `draw()`, and unified `Texture::readPixels()` /
`dumpImage()`:

```cpp
class Renderer {
 public:
  virtual ~Renderer() = default;

  virtual RendererType type() const = 0;
  virtual const RendererCaps &caps() const = 0;
  virtual bool create() { return true; }
  virtual void destroy() {}

  // Resources
  virtual std::shared_ptr<FrameBuffer> createFrameBuffer(bool offscreen) = 0;
  virtual std::shared_ptr<Texture> createTexture(const TextureDesc &desc) = 0;
  virtual std::shared_ptr<VertexArrayObject> createVertexArrayObject(const VertexArray &vertexArray) = 0;
  virtual std::shared_ptr<ShaderProgram> createShaderProgram() = 0;
  virtual std::shared_ptr<PipelineStates> createPipelineStates(const RenderStates &renderStates) = 0;
  virtual std::shared_ptr<UniformBlock> createUniformBlock(const std::string &name, int size) = 0;
  virtual std::shared_ptr<UniformSampler> createUniformSampler(const std::string &name, const TextureDesc &desc) = 0;

  // Frame & RenderPass lifecycle (all set*() bindings take effect on draw())
  virtual void beginFrame() {}
  virtual void endFrame() {}
  virtual void beginRenderPass(const std::shared_ptr<FrameBuffer> &frameBuffer, const ClearStates &states) = 0;
  virtual void setViewPort(int x, int y, int width, int height) = 0;
  virtual void setVertexArrayObject(const std::shared_ptr<VertexArrayObject> &vao) = 0;
  virtual void setShaderProgram(const std::shared_ptr<ShaderProgram> &program) = 0;
  virtual void setShaderResources(const std::shared_ptr<ShaderResources> &resources) = 0;
  virtual void setPipelineStates(const std::shared_ptr<PipelineStates> &states) = 0;
  virtual void draw() = 0;
  virtual void endRenderPass() = 0;
  virtual void waitIdle() = 0;
};
```

## Getting Started

### Prerequisites

To build the project, you need:

- CMake 3.10 or higher
- C++11 compiler for the core application (`C++17` when building the GoogleTest suite with `-DSOFTGL_BUILD_TESTS=ON`)

To use the Vulkan renderer, install the Vulkan SDK:

1. Download the Vulkan SDK from: https://vulkan.lunarg.com/sdk/home
2. Install the SDK on your system.
3. Ensure `VULKAN_SDK` (and ICD/layer environment variables if needed) is properly configured.

### Getting the Code

Clone the repository with submodules (required for GoogleTest under `tests/googletest`):

```bash
git clone --recursive https://github.com/keith2018/SoftGLRender.git
```

If you already cloned without `--recursive`, initialize submodules with:

```bash
git submodule update --init --recursive
```

### Building the Project

From the repository root:

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

To build without the test targets (no GoogleTest submodule required):

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release -DSOFTGL_BUILD_TESTS=OFF
cmake --build build --config Release
```

Executables and runtime assets are placed in `bin/`:

```bash
cd bin
./SoftGLRender
```

### Running Tests

The project includes a GoogleTest suite (`SoftGLUnitTests`) covering Base utilities, Software rasterizer & SIMD
pipelines, RHI contracts across Software/OpenGL/Vulkan, Viewer asset/GPU cache lifecycle, and runtime cross-backend
switching, as well as a headless CLI renderer (`SoftGLRenderTest`):

```bash
# Run the full CTest suite (GoogleTest + CLI smoke tests)
ctest --test-dir build --output-on-failure

# Or run the GoogleTest binary directly from bin/
cd bin
./SoftGLUnitTests

# Render a model offscreen via the CLI tool
./SoftGLRenderTest --model DamagedHelmet --renderer software --width 800 --height 600 -o helmet.png
./SoftGLRenderTest --help
```

## Directory Structure

- `assets`: GLTF/OBJ models and skybox textures (`assets.json` indexes all models and skyboxes)
- `docs`: Architecture and refactoring design documentation
- `src`: Main source code directory
    - `Base`: Core utilities (Buffer layouts, Geometry, Hash, ImageUtils, SIMD, ThreadPool, UUID)
    - `Render`: Unified RHI abstraction (`Renderer`, `Framebuffer`, `Texture`, `Vertex`, `Uniform`, `ShaderProgram`)
        - `Software`: Software renderer implementation
        - `OpenGL`: OpenGL renderer implementation
        - `Vulkan`: Vulkan renderer implementation (with SPIR-V compiler/cache and VK-GL interop)
    - `Viewer`: Pure CPU asset loading (`Model`, `Material`, `ModelLoader`), camera & orbit controller, ImGui config
      panel, and backend-isolated `Viewer` / `ViewerManager`
        - `Shader/GLSL`: GLSL shaders for OpenGL & Vulkan backends
        - `Shader/Software`: C++ vertex and fragment shaders for the Software backend
- `tests`: GoogleTest submodule (`googletest`), unit/RHI/functional/backend-switching tests, and `SoftGLRenderTest` CLI
- `third_party`: External libraries and headers

## Third Party Libraries

- `assimp` [https://github.com/assimp/assimp](https://github.com/assimp/assimp)
- `glfw` [https://github.com/glfw/glfw](https://github.com/glfw/glfw)
- `glm` [https://github.com/g-truc/glm](https://github.com/g-truc/glm)
- `glslang` [https://github.com/KhronosGroup/glslang](https://github.com/KhronosGroup/glslang)
- `googletest` [https://github.com/google/googletest](https://github.com/google/googletest)
- `imgui` [https://github.com/ocornut/imgui](https://github.com/ocornut/imgui)
- `json11` [https://github.com/dropbox/json11](https://github.com/dropbox/json11)
- `stb_image` [https://github.com/nothings/stb](https://github.com/nothings/stb)
- `vma` [https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator](https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator)

## Contributing

If you would like to contribute to the project, you are welcome to submit pull requests with bug fixes, new features, or
other improvements. Please ensure that your code is well-documented and adheres to the project's coding standards.

## License

This code is licensed under the MIT License (see [LICENSE](LICENSE)).
