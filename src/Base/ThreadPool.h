/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 */

#pragma once

#include <atomic>
#include <condition_variable>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <queue>
#include <thread>

namespace SoftGL {

class ThreadPool {
 public:

  explicit ThreadPool(const size_t threadCnt = std::thread::hardware_concurrency())
      : threadCnt_(threadCnt),
        threads_(new std::thread[threadCnt]) {
    createThreads();
  }

  ~ThreadPool() {
    waitTasksFinish();
    {
      std::lock_guard<std::mutex> lock(mutex_);
      running_ = false;
    }
    cv_.notify_all();
    joinThreads();
  }

  inline size_t getThreadCnt() const {
    return threadCnt_;
  }

  template<typename F>
  void pushTask(const F &task) {
    tasksCnt_++;
    {
      const std::lock_guard<std::mutex> lock(mutex_);
      tasks_.push(std::function<void(size_t)>(task));
    }
    cv_.notify_one();
  }

  template<typename F, typename... A>
  void pushTask(const F &task, const A &...args) {
    pushTask([task, args...] { task(args...); });
  }

  void parallelFor(size_t count, const std::function<void(size_t, size_t)> &fn) {
    if (count == 0) {
      return;
    }
    size_t workerCnt = threadCnt_.load(std::memory_order_relaxed);
    if (count == 1 || workerCnt == 0) {
      for (size_t i = 0; i < count; i++) {
        fn(i, workerCnt);
      }
      return;
    }

    {
      std::lock_guard<std::mutex> lock(mutex_);
      batchFn_ = &fn;
      batchCount_ = count;
      batchNext_.store(0, std::memory_order_relaxed);
      batchDoneWorkers_ = 0;
      batchGen_++;
    }
    cv_.notify_all();

    // Caller thread also participates with threadId = workerCnt
    while (true) {
      size_t idx = batchNext_.fetch_add(1, std::memory_order_relaxed);
      if (idx >= count) {
        break;
      }
      fn(idx, workerCnt);
    }

    {
      std::unique_lock<std::mutex> lock(mutex_);
      doneCv_.wait(lock, [this, workerCnt]() { return batchDoneWorkers_ == workerCnt; });
      batchFn_ = nullptr;
    }
  }

  void waitTasksFinish() const {
    std::unique_lock<std::mutex> lock(mutex_);
    doneCv_.wait(lock, [this]() {
      if (!paused) {
        return tasksCnt_.load(std::memory_order_acquire) == 0;
      }
      return tasksCnt_.load(std::memory_order_acquire) == tasks_.size();
    });
  }

  std::atomic<bool> paused{false};

 private:
  void createThreads() {
    for (size_t i = 0; i < threadCnt_; i++) {
      threads_[i] = std::thread(&ThreadPool::taskWorker, this, i);
    }
  }

  void joinThreads() {
    for (size_t i = 0; i < threadCnt_; i++) {
      threads_[i].join();
    }
  }

  void taskWorker(size_t threadId) {
    size_t myGen = 0;
    while (true) {
      std::function<void(size_t)> singleTask;
      const std::function<void(size_t, size_t)> *batchFn = nullptr;
      size_t batchCount = 0;
      bool isBatch = false;

      {
        std::unique_lock<std::mutex> lock(mutex_);
        cv_.wait(lock, [this, myGen]() {
          return !running_ || batchGen_ != myGen || (!paused && !tasks_.empty());
        });
        if (!running_ && tasks_.empty() && batchGen_ == myGen) {
          return;
        }
        if (batchGen_ != myGen) {
          myGen = batchGen_;
          batchFn = batchFn_;
          batchCount = batchCount_;
          isBatch = true;
        } else if (!paused && !tasks_.empty()) {
          singleTask = std::move(tasks_.front());
          tasks_.pop();
        }
      }

      if (isBatch) {
        while (true) {
          size_t idx = batchNext_.fetch_add(1, std::memory_order_relaxed);
          if (idx >= batchCount) {
            break;
          }
          (*batchFn)(idx, threadId);
        }
        std::lock_guard<std::mutex> lock(mutex_);
        batchDoneWorkers_++;
        if (batchDoneWorkers_ == threadCnt_.load(std::memory_order_relaxed)) {
          doneCv_.notify_one();
        }
      } else if (singleTask) {
        singleTask(threadId);
        size_t rem = tasksCnt_.fetch_sub(1, std::memory_order_acq_rel) - 1;
        if (rem == 0 || paused) {
          std::lock_guard<std::mutex> lock(mutex_);
          doneCv_.notify_all();
        }
      }
    }
  }

 private:
  mutable std::mutex mutex_ = {};
  mutable std::condition_variable cv_;
  mutable std::condition_variable doneCv_;
  bool running_ = true;

  std::unique_ptr<std::thread[]> threads_;
  std::atomic<size_t> threadCnt_{0};

  std::queue<std::function<void(size_t)>> tasks_ = {};
  std::atomic<size_t> tasksCnt_{0};

  const std::function<void(size_t, size_t)> *batchFn_ = nullptr;
  size_t batchCount_ = 0;
  size_t batchGen_ = 0;
  size_t batchDoneWorkers_ = 0;
  std::atomic<size_t> batchNext_{0};
};

}
