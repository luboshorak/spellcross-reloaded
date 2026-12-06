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

#include <chrono>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>

// Diagnostics must never change whether a retail data set can be loaded.
// Flush each record before posting GUI events so the last item survives a crash.
namespace spellcross_startup_log
{
    struct Session
    {
        std::mutex mutex;
        std::ofstream stream;
        std::filesystem::path path;
        std::chrono::steady_clock::time_point started;
    };

    inline Session& Current()
    {
        static Session session;
        return session;
    }

    inline std::filesystem::path Begin(const std::filesystem::path& config,
        const std::filesystem::path& runtime_root = {}) noexcept
    {
        try
        {
            auto& session = Current();
            std::lock_guard<std::mutex> lock(session.mutex);
            session.stream.close();
            session.path.clear();
            session.started = std::chrono::steady_clock::now();
            std::error_code ec;
            auto directory = runtime_root.empty()
                ? std::filesystem::absolute(config, ec).parent_path()
                : std::filesystem::absolute(runtime_root, ec);
            for (int attempt = 0; attempt < 2; ++attempt)
            {
                if (attempt == 1)
                {
                    ec.clear();
                    directory = std::filesystem::temp_directory_path(ec);
                }
                if (ec || directory.empty())
                    continue;
                const auto debug_directory = directory / "debug";
                std::filesystem::create_directories(debug_directory, ec);
                if (ec) continue;
                const auto path = debug_directory / "Spellcross-startup.log";
                session.stream.clear();
                session.stream.open(path, std::ios::binary | std::ios::trunc);
                if (!session.stream)
                    continue;
                session.path = path;
                session.stream << "Spellcross data loader started\n";
                session.stream.flush();
                return path;
            }
        }
        catch (...) {} // Logging failure must not fail startup.
        return {};
    }

    inline void Write(const char* kind, const std::string& message) noexcept
    {
        try
        {
            auto& session = Current();
            std::lock_guard<std::mutex> lock(session.mutex);
            if (!session.stream)
                return;
            const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - session.started).count();
            session.stream << '[' << elapsed << " ms] " << kind << ": ";
            // Retain resource-name bytes; do not run game data through a decoder.
            session.stream.write(message.data(), static_cast<std::streamsize>(message.size()));
            session.stream << '\n';
            session.stream.flush();
        }
        catch (...) {}
    }
}
