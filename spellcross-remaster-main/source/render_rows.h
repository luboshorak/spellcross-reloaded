//=============================================================================
// Spellcross Reloaded
// https://github.com/luboshorak/spellcross-reloaded
// CPAL-1.0 applies only to designated project-owned contributions.
// Previously granted MIT and third-party rights remain in force.
//=============================================================================
/*
 * The contents of this file are subject to the Common Public Attribution License Version 1.0 (the "License"); you may not use this file except in compliance with the License. You may obtain a copy of the License at https://opensource.org/license/cpal-1-0. The License is based on the Mozilla Public License Version 1.1 but Sections 14 and 15 have been added to cover use of software over a computer network and provide for limited attribution for the Original Developer. In addition, Exhibit A has been modified to be consistent with Exhibit B.
 * Software distributed under the License is distributed on an "AS IS" basis, WITHOUT WARRANTY OF ANY KIND, either express or implied. See the License for the specific language governing rights and limitations under the License.
 * The Original Code is Spellcross Reloaded restoration code covered by CPAL-1.0.
 * The Initial Developer and Original Developer of the Original Code is Luboš Horák. All portions of the code written by Luboš Horák and covered by this License are Copyright (c) 2026 Luboš Horák. All Rights Reserved.
 * Contributor: see docs/legal/AUTHORS.md and the Git history.
 * SPDX-License-Identifier: CPAL-1.0
 * Previously granted MIT rights are not withdrawn; see docs/legal/LICENSING.md.
 */

#pragma once
#include <algorithm>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace spellcross_render_rows
{
    // One UI-thread-owned pool. All jobs are synchronous, immutable input,
    // disjoint output scanlines. Never call wx or game logic from a worker.
    class Pool
    {
        std::mutex mutex;
        std::condition_variable ready,finished;
        std::vector<std::thread> workers;
        std::function<void(int,int)> job;
        std::uint64_t generation=0;
        int height=0,remaining=0;
        bool stopping=false;
        void Worker(int index)
        {
            std::uint64_t seen=0;
            std::unique_lock<std::mutex> lock(mutex);
            for(;;)
            {
                ready.wait(lock,[&]{return stopping||generation!=seen;});
                if(stopping) return;
                seen=generation;
                const int n=static_cast<int>(workers.size())+1;
                const int begin=height*index/n,end=height*(index+1)/n;
                lock.unlock();
                job(begin,end);
                lock.lock();
                if(--remaining==0) finished.notify_one();
            }
        }
    public:
        Pool()
        {
            const unsigned n=std::clamp(std::thread::hardware_concurrency(),1u,8u);
            workers.reserve(n-1);
            for(unsigned i=1;i<n;++i)
            {
                try { workers.emplace_back([this,i]{Worker(static_cast<int>(i));}); }
                catch(...) { break; }
            }
        }
        ~Pool()
        {
            { std::lock_guard<std::mutex> lock(mutex); stopping=true; }
            ready.notify_all();
            for(auto& worker:workers) worker.join();
        }
        template<class Fn> void Run(int h,const Fn& fn)
        {
            if(workers.empty()||h<64) { fn(0,h); return; }
            const int n=static_cast<int>(workers.size())+1;
            {
                std::lock_guard<std::mutex> lock(mutex);
                job=fn; height=h; remaining=n-1; ++generation;
            }
            ready.notify_all();
            fn(0,h/n);
            std::unique_lock<std::mutex> lock(mutex);
            finished.wait(lock,[&]{return remaining==0;});
            job={};
        }
    };
    inline Pool& SharedPool() { static thread_local Pool pool; return pool; }
    template<class Fn> void Run(int height,bool parallel,const Fn& fn)
    {
        if(!parallel) { fn(0,height); return; }
        SharedPool().Run(height,fn);
    }
}
