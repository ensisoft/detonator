// Copyright (C) 2020-2021 Sami Väisänen
// Copyright (C) 2020-2021 Ensisoft http://www.ensisoft.com
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.

#define ENGINE_DLL_IMPLEMENTATION

#include <atomic>
#include <memory>
#include <mutex>

#include "base/logging.h"
#include "base/threadpool.h"
#include "engine/library/library.h"
#include "engine/loader.h"

// helper stuff for dependency management for now.
// see interface.h for more details.

namespace interop {
    IRuntime::~IRuntime()
    {}
}

extern "C" {
ENGINE_DLL_EXPORT void Gamestudio_CreateFileLoaders(Gamestudio_Loaders* out)
{
    out->ContentLoader  = engine::JsonFileClassLoader::Create();
    out->ResourceLoader = engine::FileResourceLoader::Create();
}

ENGINE_DLL_EXPORT void Gamestudio_CreateRuntime(interop::IRuntime** factory)
{
    // The thread pool is a process wide global of the library (base::GetGlobalThreadPool) that the engine, the scene, the
    // particle engines and the audio use. A host such as the editor can create several runtimes from the same library at the
    // same time, for example a play window and a preview window, and if every runtime had its own thread pool they would all
    // fight over the one global: the last created pool would be used by every engine and the first destroyed runtime would
    // reset the global for all the others. So all the runtimes share one thread pool. It's created when the first runtime is
    // created and destroyed with the last one. The threads that the runtimes ask for are added once.
    class SharedState {
    public:
        static std::shared_ptr<SharedState> Acquire()
        {
            static std::mutex mutex;
            static std::weak_ptr<SharedState> weak;
            std::lock_guard<std::mutex> lock(mutex);
            auto state = weak.lock();
            if (!state)
            {
                state = std::make_shared<SharedState>();
                weak = state;
            }
            return state;
        }
        SharedState()
        {
            DEBUG("Created library binary interop runtime thread pool.");
            base::SetGlobalThreadPool(&mThreadPool);
        }
       ~SharedState()
        {
            DEBUG("Delete library binary interop runtime thread pool.");
            base::SetGlobalThreadPool(nullptr);
            // the thread pool shuts down its threads in its destructor
        }
        void AddRealThread(size_t threadId)
        {
            std::lock_guard<std::mutex> lock(mMutex);
            if (!mThreadPool.HasThread(threadId))
                mThreadPool.AddRealThread(threadId);
        }
        void AddMainThread()
        {
            std::lock_guard<std::mutex> lock(mMutex);
            if (!mHaveMainThread)
            {
                mThreadPool.AddMainThread();
                mHaveMainThread = true;
            }
        }
        void ExecuteMainThread()
        {
            mThreadPool.ExecuteMainThread();
        }
        // Shut down the threads when there's only one runtime left that is using the pool. When others are
        // still using the pool the threads must keep running.
        void ShutdownThreads(unsigned num_runtimes)
        {
            std::lock_guard<std::mutex> lock(mMutex);
            if (num_runtimes > 1)
                return;
            mThreadPool.Shutdown();
            mHaveMainThread = false;
        }
        void SetGlobalTraceWriter(base::TraceWriter* writer)
        {
            mThreadPool.SetThreadTraceWriter(writer);
        }
        void EnableTracing(bool on_off)
        {
            mThreadPool.EnableThreadTrace(on_off);
        }
        unsigned AddRuntime() noexcept
        { return ++mNumRuntimes; }
        unsigned RemoveRuntime() noexcept
        { return --mNumRuntimes; }
        unsigned GetNumRuntimes() const noexcept
        { return mNumRuntimes; }
    private:
        std::mutex mMutex;
        base::ThreadPool mThreadPool;
        bool mHaveMainThread = false;
        std::atomic<unsigned> mNumRuntimes = 0;
    };

    class Runtime : public interop::IRuntime {
    public:
       ~Runtime() override
        {
            DEBUG("Delete library binary interop runtime.");
            mState->RemoveRuntime();
        }
        Runtime() : mState(SharedState::Acquire())
        {
            DEBUG("Created library binary interop runtime.");
            mState->AddRuntime();
        }
        void AddRealThread(size_t threadId) override
        {
            mState->AddRealThread(threadId);
        }
        void AddMainThread() override
        {
            mState->AddMainThread();
        }
        void ShutdownThreads() override
        {
            mState->ShutdownThreads(mState->GetNumRuntimes());
        }
        void ExecuteMainThread() override
        {
            mState->ExecuteMainThread();
        }

        void SetGlobalLogger(base::Logger* logger) override
        {
            base::SetGlobalLog(logger);
        }
        void EnableLogEvent(base::LogEvent event, bool on_off) override
        {
            base::EnableLogEvent(event, on_off);
        }
        void SetThisThreadTracer(base::TraceLog* tracer) override
        {
            base::SetThreadTrace(tracer);
        }

        void SetGlobalTraceWriter(base::TraceWriter* writer) override
        {
            mState->SetGlobalTraceWriter(writer);
        }
        void EnableTracing(bool on_off) override
        {
            base::EnableTracing(on_off);

            mState->EnableTracing(on_off);
        }

        void Release() override
        {
            delete this;
        }
    private:
        std::shared_ptr<SharedState> mState;
    };
    *factory = new Runtime();
}

} // extern "C"
