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

// Original provenance and historical license notice:
//=============================================================================
// Top level functions, wxWidgets GUI.
// 
// Original code from the Spellcross Map Editor project.
// (c) 2021-2025, Stanislav Maslan, s.maslan@seznam.cz
// url: https://github.com/smaslan/spellcross-map-edit
// Distributed under MIT license, https://opensource.org/licenses/MIT.
//=============================================================================

// 
// For compilers that support precompilation, includes "wx/wx.h".
//#define wxMSVC_VERSION_ABI_COMPAT
#include <wx/wxprec.h>
//#include <wx/msw/wx.rc>
#ifndef WX_PRECOMP
#include <wx/wx.h>
#endif

#include <wx/dcgraph.h>
#include <wx/dcbuffer.h>
#include <wx/rawbmp.h>
#include <wx/timer.h>
#include <wx/filedlg.h>
#include <wx/dirdlg.h>
#include <wx/choicdlg.h>
#include <wx/progdlg.h>
#include <wx/richmsgdlg.h>
#ifdef _WIN32
#include <windows.h>
#include <wininet.h>
#pragma comment(lib, "wininet.lib")
#endif
#include "../iso9660_import.h"
#include "../game_menu_bar.h"
#include "../menu_video_names.h"
#include "../game_controls.h"
#include "../game_autodeploy.h"
#include "../game_audio_settings.h"
#include "../tactical_movement_presentation.h"
#include "../game_dialogs.h"
#include "../mission_debrief_layout.h"
#include <wx/slider.h>
#include <wx/stdpaths.h>
#include <wx/utils.h>
#include <wx/event.h>

#include <filesystem>
#include <algorithm>
#include <codecvt>
#include <tuple>
#include <string>
#include <chrono>
#include <cmath>
#include <cctype>
#include <future>
#include <thread>
#include <memory>
#include <map>

#include "../resource.h"
#include "../app_identity.h"
#include "../release_update.h"
#include "../main.h"
#include "../tactical_replay.h"
#include "../tactical_range_input.h"
#include "../tactical_cursor_rules.h"
#include "../tactical_quick_unit_category.h"
#include "../campaign_company_identity.h"
#include "../unit_health_display.h"
#include "../other.h"
#include "../simpleini.h"
#include "../spellcross.h"
#include "../spell_ui_locale.h"
#include "../display_settings.h"
#include "../render_perf.h"
#include "../map.h"
#include "../runtime_diagnostics.h"
#include "../strategic_generated_spawn_rules.h"
#include "../strategic_battle_recovery_rules.h"
#include "../portable_level_def_path.h"

#include "../level.h"
#include <wx/filedlg.h>
#include <wx/msgdlg.h>
#include <wx/busyinfo.h>
#include "../forms/form_level.h"
#include "../forms/tactical_unit_info.h"

#include <cctype>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>
#include <fstream>
#include <sstream>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <initializer_list>
#include <limits>

#include "main_startup_internal.h"

namespace spellcross_main_detail
{
    static bool IsUsableConfig(const std::filesystem::path& path)
    {
        namespace fs = std::filesystem;

        std::error_code ec;
        if (!fs::is_regular_file(path, ec) || ec || fs::file_size(path, ec) == 0 || ec)
            return false;

        CSimpleIniA probe;
        probe.SetUnicode();
        if (probe.LoadFile(path.wstring().c_str()) != SI_OK)
            return false;

        const char* spell_path = probe.GetValue("SPELCROS", "spell_path", "");
        return spell_path && *spell_path;
    }

    static std::filesystem::path FindRuntimeRoot(const std::filesystem::path& executable_dir,
        const std::filesystem::path& startup_dir)
    {
        namespace fs = std::filesystem;

        const auto find_from = [](fs::path dir) -> fs::path
        {
            std::error_code ec;
            for (;;)
            {
                if (fs::is_regular_file(dir / "data" / "units.fsa", ec) && !ec)
                    return dir;
                ec.clear();

                const fs::path parent = dir.parent_path();
                if (parent.empty() || parent == dir)
                    break;
                dir = parent;
            }
            return {};
        };

        if (auto root = find_from(executable_dir); !root.empty())
            return root;
        if (auto root = find_from(startup_dir); !root.empty())
            return root;
        return executable_dir;
    }

    static std::filesystem::path FindConfigPath(const std::filesystem::path& executable_dir,
        const std::filesystem::path& runtime_root,
        const std::filesystem::path& startup_dir)
    {
        namespace fs = std::filesystem;

        // A source checkout has a committed defaults template. Always use
        // the one ignored config alongside it, regardless of which MSVC
        // Debug/Release executable launched the game (or whether an older
        // config.ini still exists inside a build-output directory).
        // A portable ZIP has no source template and keeps its configuration
        // next to the executable as before.
        std::error_code ec;
        const fs::path checkout_source = runtime_root / "source";
        if (fs::is_regular_file(checkout_source / "config.example.ini", ec) && !ec)
            return fs::absolute(checkout_source / "config.ini").lexically_normal();
        ec.clear();

        // Prefer a config placed next to the executable even when it is empty.
        // A fresh release is allowed to ship an empty config.ini; the startup
        // source wizard will populate it instead of rejecting it outright.
        std::vector<fs::path> candidates = {
            executable_dir / "config.ini",
            runtime_root / "config.ini",
            runtime_root / "source" / "config.ini",
            startup_dir / "config.ini",
            startup_dir / "source" / "config.ini"
        };

        fs::path dir = executable_dir;
        for (;;)
        {
            candidates.push_back(dir / "config.ini");
            candidates.push_back(dir / "source" / "config.ini");
            const fs::path parent = dir.parent_path();
            if (parent.empty() || parent == dir)
                break;
            dir = parent;
        }

        for (const auto& candidate : candidates)
        {
            if (fs::is_regular_file(candidate, ec) && !ec)
                return fs::absolute(candidate).lexically_normal();
            ec.clear();
        }

        // Portable release / new standalone installation.
        return fs::absolute(executable_dir / "config.ini").lexically_normal();
    }

    std::string to_lower(std::string s)
    {
        for (char& ch : s)
        {
            const unsigned char uch = static_cast<unsigned char>(ch);
            ch = static_cast<char>(std::tolower(uch));
        }
        return s;
    }

    static std::filesystem::path FindFileCaseInsensitive(const std::filesystem::path& dir,
        const std::string& wanted)
    {
        namespace fs = std::filesystem;

        std::error_code ec;
        if (!fs::exists(dir, ec) || ec)
            return {};
        if (!fs::is_directory(dir, ec) || ec)
            return {};

        const std::string w = to_lower(wanted);

        // skip_permission_denied = ať to nezdechne na právech
        for (const auto& de : fs::directory_iterator(dir, fs::directory_options::skip_permission_denied, ec))
        {
            if (ec)
                break;

            if (!de.is_regular_file(ec) || ec)
            {
                ec.clear();
                continue;
            }

            const std::string fn = to_lower(de.path().filename().string());
            if (fn == w)
                return de.path();
        }

        return {};
    }

    std::filesystem::path FindSpellDataFile(const std::filesystem::path& root,
        const std::string& filename)
    {
        namespace fs = std::filesystem;
        fs::path temp_common = fs::current_path() / "temp" / "COMMON";
        const fs::path exe_common = fs::path(wxStandardPaths::Get().GetExecutablePath().ToStdWstring())
            .parent_path() / "temp" / "COMMON";

        const std::vector<std::filesystem::path> candidates = {
            root,
            root / "DATA",
            root / "COMMON",
            root / "DATA" / "COMMON",
            root / "CD",
            root / "DATA" / "CD",
            exe_common,
            temp_common,
        };

        for (const auto& dir : candidates)
        {
            auto found = FindFileCaseInsensitive(dir, filename);
            if (!found.empty())
                return found;
        }
        return {};
    }


    static std::filesystem::path ResolveStartupConfigPath(const char* value,
        const std::filesystem::path& config_path,
        const std::filesystem::path& executable_dir)
    {
        namespace fs = std::filesystem;
        if (!value || !*value)
            return {};

        const fs::path configured = char2wstring(value);
        if (configured.is_absolute())
            return configured.lexically_normal();

        std::vector<fs::path> roots = {
            fs::current_path(), config_path.parent_path(), executable_dir
        };
        std::error_code ec;
        for (const auto& root : roots)
        {
            const fs::path candidate = (root / configured).lexically_normal();
            if (fs::exists(candidate, ec) && !ec)
                return candidate;
            ec.clear();
        }
        return (config_path.parent_path() / configured).lexically_normal();
    }

    static bool FileNameEquals(const std::filesystem::path& path, const std::string& expected)
    {
        return to_lower(path.filename().string()) == to_lower(expected);
    }

    static bool IsValidSourceFile(const std::filesystem::path& path, const std::string& expected)
    {
        std::error_code ec;
        return !path.empty() && FileNameEquals(path, expected) &&
            std::filesystem::is_regular_file(path, ec) && !ec &&
            std::filesystem::file_size(path, ec) > 0 && !ec;
    }

    static std::string ConfigPathValue(const std::filesystem::path& path,
        const std::filesystem::path& config_path,
        const std::filesystem::path& runtime_root)
    {
        namespace fs = std::filesystem;
        std::error_code ec;
        const fs::path abs = fs::absolute(path, ec).lexically_normal();
        const std::vector<fs::path> bases = { config_path.parent_path(), runtime_root };
        for (const auto& base : bases)
        {
            if (base.empty()) continue;
            const fs::path rel = abs.lexically_relative(fs::absolute(base, ec).lexically_normal());
            if (!rel.empty())
            {
                const auto first = rel.begin();
                if (first != rel.end() && first->string() != "..")
                    return wstring2string(rel.wstring());
            }
        }
        return wstring2string(abs.wstring());
    }

    struct InstallDtaEntry
    {
        std::string name;
        std::uint32_t offset = 0;
        std::uint32_t size = 0;
        std::uint32_t directory_index = 0;
    };

    static bool ReadInstallDtaU32(std::ifstream& f, std::uint32_t& value)
    {
        unsigned char b[4] = {};
        f.read(reinterpret_cast<char*>(b), 4);
        if (!f)
            return false;
        value = static_cast<std::uint32_t>(b[0]) |
            (static_cast<std::uint32_t>(b[1]) << 8) |
            (static_cast<std::uint32_t>(b[2]) << 16) |
            (static_cast<std::uint32_t>(b[3]) << 24);
        return true;
    }

    // INSTALL.DTA is the original DOS installer's payload container. Its layout is:
    //   u32 directory-block-size
    //   u32 directory-count + NUL-terminated directory names
    //   u32 file-count
    //   file-count * { char name[13], u32 absolute_offset, u32 size, u32 directory_index }
    // File payloads are stored raw at the recorded absolute offsets.
    static bool ReadInstallDtaIndex(const std::filesystem::path& dta_path,
        std::vector<std::string>& directories,
        std::vector<InstallDtaEntry>& entries,
        std::string& error)
    {
        namespace fs = std::filesystem;
        directories.clear();
        entries.clear();
        error.clear();

        std::ifstream f(dta_path, std::ios::binary);
        if (!f)
        {
            error = "Cannot open INSTALL.DTA.";
            return false;
        }

        std::error_code ec;
        const std::uintmax_t total_size = fs::file_size(dta_path, ec);
        if (ec || total_size < 16)
        {
            error = "INSTALL.DTA is empty or invalid.";
            return false;
        }

        std::uint32_t directory_block_size = 0;
        std::uint32_t directory_count = 0;
        if (!ReadInstallDtaU32(f, directory_block_size) ||
            !ReadInstallDtaU32(f, directory_count) ||
            directory_block_size < 4 || directory_block_size > 1024 * 1024 ||
            directory_count == 0 || directory_count > 1024)
        {
            error = "INSTALL.DTA has an invalid directory table.";
            return false;
        }

        directories.reserve(directory_count);
        for (std::uint32_t i = 0; i < directory_count; ++i)
        {
            std::string dir;
            for (size_t guard = 0; guard < 4096; ++guard)
            {
                char ch = 0;
                f.read(&ch, 1);
                if (!f)
                {
                    error = "INSTALL.DTA directory table is truncated.";
                    return false;
                }
                if (ch == '\0')
                    break;
                dir.push_back(ch);
                if (guard == 4095)
                {
                    error = "INSTALL.DTA contains an invalid directory name.";
                    return false;
                }
            }
            directories.push_back(dir);
        }

        // The first DWORD describes the whole directory block beginning at byte 4.
        // Seek to its end instead of relying on exact string packing/padding.
        const std::uint64_t file_count_pos = 4ull + static_cast<std::uint64_t>(directory_block_size);
        if (file_count_pos + 4ull > total_size)
        {
            error = "INSTALL.DTA directory table points outside the file.";
            return false;
        }
        f.clear();
        f.seekg(static_cast<std::streamoff>(file_count_pos), std::ios::beg);

        std::uint32_t file_count = 0;
        if (!ReadInstallDtaU32(f, file_count) || file_count == 0 || file_count > 100000)
        {
            error = "INSTALL.DTA has an invalid file table.";
            return false;
        }

        const std::uint64_t records_end = file_count_pos + 4ull + static_cast<std::uint64_t>(file_count) * 25ull;
        if (records_end > total_size)
        {
            error = "INSTALL.DTA file table is truncated.";
            return false;
        }

        entries.reserve(file_count);
        for (std::uint32_t i = 0; i < file_count; ++i)
        {
            char raw_name[13] = {};
            f.read(raw_name, sizeof(raw_name));
            if (!f)
            {
                error = "INSTALL.DTA file table is truncated.";
                return false;
            }

            InstallDtaEntry entry;
            size_t name_len = 0;
            while (name_len < sizeof(raw_name) && raw_name[name_len] != '\0')
                ++name_len;
            entry.name.assign(raw_name, raw_name + name_len);

            if (!ReadInstallDtaU32(f, entry.offset) ||
                !ReadInstallDtaU32(f, entry.size) ||
                !ReadInstallDtaU32(f, entry.directory_index))
            {
                error = "INSTALL.DTA file table is truncated.";
                return false;
            }

            if (entry.name.empty() || entry.directory_index >= directories.size() ||
                static_cast<std::uint64_t>(entry.offset) + static_cast<std::uint64_t>(entry.size) > total_size)
            {
                error = "INSTALL.DTA contains an invalid file entry.";
                return false;
            }
            entries.push_back(entry);
        }

        return true;
    }

    static bool InstallDtaSegmentMatchesFile(std::ifstream& dta,
        std::uint64_t offset,
        std::uint64_t size,
        const std::filesystem::path& destination)
    {
        namespace fs = std::filesystem;
        std::error_code ec;
        if (!fs::is_regular_file(destination, ec) || ec || fs::file_size(destination, ec) != size || ec)
            return false;

        std::ifstream out(destination, std::ios::binary);
        if (!out)
            return false;

        dta.clear();
        dta.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
        if (!dta)
            return false;

        std::vector<char> a(1024 * 1024);
        std::vector<char> b(a.size());
        std::uint64_t remaining = size;
        while (remaining)
        {
            const size_t chunk = static_cast<size_t>(std::min<std::uint64_t>(remaining, a.size()));
            dta.read(a.data(), static_cast<std::streamsize>(chunk));
            out.read(b.data(), static_cast<std::streamsize>(chunk));
            if (!dta || !out || !std::equal(a.begin(), a.begin() + chunk, b.begin()))
                return false;
            remaining -= chunk;
        }
        return true;
    }

    static bool ExtractInstallDtaDataFiles(const std::filesystem::path& dta_path,
        const std::filesystem::path& destination_data_dir,
        std::vector<std::filesystem::path>& extracted,
        std::string& error)
    {
        namespace fs = std::filesystem;
        extracted.clear();
        error.clear();

        std::vector<std::string> directories;
        std::vector<InstallDtaEntry> entries;
        if (!ReadInstallDtaIndex(dta_path, directories, entries, error))
            return false;

        std::error_code ec;
        fs::create_directories(destination_data_dir, ec);
        if (ec)
        {
            error = "Cannot create the local Spellcross game-data folder: " + ec.message();
            return false;
        }

        std::ifstream dta(dta_path, std::ios::binary);
        if (!dta)
        {
            error = "Cannot reopen INSTALL.DTA for extraction.";
            return false;
        }

        std::vector<char> buffer(1024 * 1024);
        for (const auto& entry : entries)
        {
            const std::string dir_name = to_lower(directories[entry.directory_index]);
            if (dir_name != "data")
                continue;

            // INSTALL.DTA uses DOS 8.3 names. Reject anything path-like even if a
            // damaged/custom image contains it; extraction must stay inside our folder.
            if (entry.name.find('/') != std::string::npos || entry.name.find('\\') != std::string::npos ||
                entry.name == "." || entry.name == "..")
                continue;

            const fs::path destination = destination_data_dir / fs::path(entry.name);
            if (InstallDtaSegmentMatchesFile(dta, entry.offset, entry.size, destination))
            {
                extracted.push_back(destination);
                continue;
            }

            dta.clear();
            dta.seekg(static_cast<std::streamoff>(entry.offset), std::ios::beg);
            if (!dta)
            {
                error = "Cannot seek to " + entry.name + " inside INSTALL.DTA.";
                return false;
            }

            fs::path partial = destination;
            partial += L".partial";
            std::ofstream out(partial, std::ios::binary | std::ios::trunc);
            if (!out)
            {
                error = "Cannot create " + destination.string() + ".";
                return false;
            }

            std::uint64_t remaining = entry.size;
            while (remaining)
            {
                const size_t chunk = static_cast<size_t>(std::min<std::uint64_t>(remaining, buffer.size()));
                dta.read(buffer.data(), static_cast<std::streamsize>(chunk));
                if (!dta)
                {
                    out.close();
                    fs::remove(partial, ec);
                    error = "INSTALL.DTA is truncated while extracting " + entry.name + ".";
                    return false;
                }
                out.write(buffer.data(), static_cast<std::streamsize>(chunk));
                if (!out)
                {
                    out.close();
                    fs::remove(partial, ec);
                    error = "Writing " + destination.string() + " failed.";
                    return false;
                }
                remaining -= chunk;
            }
            out.close();

            fs::remove(destination, ec);
            ec.clear();
            fs::rename(partial, destination, ec);
            if (ec)
            {
                fs::remove(partial, ec);
                error = "Cannot finalize " + destination.string() + ".";
                return false;
            }
            extracted.push_back(destination);
        }

        if (extracted.empty())
        {
            error = "INSTALL.DTA was readable, but it did not contain a DATA payload.";
            return false;
        }
        return true;
    }

    static bool CopyCdArchiveIfPresent(const std::filesystem::path& cd_data_dir,
        const std::filesystem::path& destination_data_dir,
        const std::string& source_name,
        const std::string& destination_name,
        std::filesystem::path* copied_path = nullptr)
    {
        namespace fs = std::filesystem;
        const fs::path source = FindFileCaseInsensitive(cd_data_dir, source_name);
        if (source.empty())
            return false;

        std::error_code ec;
        fs::create_directories(destination_data_dir, ec);
        if (ec)
            return false;

        const fs::path destination = destination_data_dir / destination_name;
        // CD import is an explicit repair/import operation, so overwrite the
        // local sidecar. This also repairs a same-sized but corrupted old copy.
        fs::copy_file(source, destination, fs::copy_options::overwrite_existing, ec);
        if (ec)
            return false;
        if (copied_path)
            *copied_path = destination;
        return true;
    }

    static std::filesystem::path FindInstallDtaFromCdSelection(const std::filesystem::path& selected)
    {
        namespace fs = std::filesystem;
        if (selected.empty())
            return {};

        fs::path found = FindFileCaseInsensitive(selected, "INSTALL.DTA");
        if (!found.empty())
            return found;
        found = FindFileCaseInsensitive(selected / "DATA", "INSTALL.DTA");
        if (!found.empty())
            return found;
        return {};
    }

    // Download a user-selected, public CZ/EN Spellcross ISO to a private cache.
    // The same ISO9660/INSTALL.DTA import pipeline handles downloaded and local
    // images; downloading must not bypass archive validation or per-file setup.
    static bool DownloadOriginalSpellcrossIso(const std::filesystem::path& runtime_root,
        bool czech, std::filesystem::path& iso_path)
    {
        namespace fs = std::filesystem;
        const wchar_t* url = czech
            ? L"https://spellcross.czech-games.net/wp-content/uploads/ISO/Spellcross_CS.iso"
            : L"https://spellcross.czech-games.net/wp-content/uploads/ISO/Spellcross_EN.iso";
        const fs::path cache = runtime_root / "game_data" / "downloads";
        iso_path = cache / (czech ? L"Spellcross_CS.iso" : L"Spellcross_EN.iso");
        auto validIsoFile = [](const fs::path& p) -> bool
        {
            std::error_code ec;
            if (!fs::is_regular_file(p, ec) || ec || fs::file_size(p, ec) < 34816 || ec)
                return false;
            std::ifstream stream(p, std::ios::binary);
            char magic[5] = {};
            stream.seekg(32769); // ISO9660 primary volume descriptor signature
            stream.read(magic, sizeof(magic));
            return stream && std::memcmp(magic, "CD001", sizeof(magic)) == 0;
        };

        // Some Cloudflare configurations allow a human browser download but
        // challenge WinINet clients even when the ISO URL is a direct link.
        // Keep the original source wizard usable on HTTP 403/503/TLS errors:
        // the browser downloads the file, then our normal importer reads it.
        auto browserFallback = [&](const wxString& diagnosis) -> bool
        {
            wxMessageDialog message(nullptr,
                diagnosis + "\n\nThe host may require a browser (Cloudflare). "
                "Open the same direct ISO link in your default browser and "
                "then select the downloaded file for automatic import?",
                "Spellcross ISO download", wxYES_NO | wxICON_WARNING);
            message.SetYesNoLabels("Open browser", "Back to setup");
            if (message.ShowModal() != wxID_YES)
                return false;
            if (!wxLaunchDefaultBrowser(wxString(url)))
            {
                wxMessageBox("Could not open the web browser. "
                    "Please choose Select an ISO image file in the setup.",
                    "ISO download", wxOK | wxICON_WARNING);
                return false;
            }
            wxFileDialog select(nullptr, "Select the ISO downloaded by your browser",
                wxEmptyString, czech ? "Spellcross_CS.iso" : "Spellcross_EN.iso",
                "ISO images (*.iso)|*.iso|All files (*.*)|*.*",
                wxFD_OPEN | wxFD_FILE_MUST_EXIST);
            if (select.ShowModal() != wxID_OK)
                return false;
            const fs::path selected(select.GetPath().ToStdWstring());
            if (!validIsoFile(selected))
            {
                wxMessageBox("The selected file is not a complete ISO9660 image. "
                    "Check that the download is finished and select the actual ISO.",
                    "ISO download", wxOK | wxICON_ERROR);
                return false;
            }
            iso_path = selected;
            return true;
        };

        if (validIsoFile(iso_path))
        {
            wxMessageDialog cached(nullptr,
                "A previously downloaded Spellcross ISO is already available.\n\n"
                "Use it without downloading again?",
                "Spellcross ISO", wxYES_NO | wxICON_QUESTION);
            if (cached.ShowModal() == wxID_YES)
                return true;
        }

#ifndef _WIN32
        return browserFallback("Automatic ISO download is not supported on this platform.");
#else
        std::error_code ec;
        fs::create_directories(cache, ec);
        if (ec)
        {
            wxMessageBox("Cannot create the ISO cache folder.", "ISO download",
                wxOK | wxICON_ERROR);
            return false;
        }
        fs::path part = iso_path;
        part += L".part";
        fs::remove(part, ec);

        // WinINet performs HTTPS verification and follows normal HTTP redirects.
        HINTERNET session = InternetOpenW(
            L"Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
            L"(KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36",
            INTERNET_OPEN_TYPE_PRECONFIG,
            nullptr, nullptr, 0);
        if (!session)
        {
            return browserFallback(wxString::Format(
                "Cannot initialize HTTPS download (Windows error %lu).",
                static_cast<unsigned long>(GetLastError())));
        }
        DWORD timeout = 30000;
        InternetSetOptionW(session, INTERNET_OPTION_CONNECT_TIMEOUT, &timeout, sizeof(timeout));
        InternetSetOptionW(session, INTERNET_OPTION_RECEIVE_TIMEOUT, &timeout, sizeof(timeout));
        const wchar_t* headers =
            L"Accept: */*\r\n"
            L"Accept-Language: cs-CZ,cs;q=0.9,en;q=0.8\r\n"
            L"Referer: https://spellcross.czech-games.net/\r\n";
        HINTERNET request = InternetOpenUrlW(session, url, headers,
            static_cast<DWORD>(-1), INTERNET_FLAG_SECURE | INTERNET_FLAG_RELOAD |
            INTERNET_FLAG_NO_CACHE_WRITE, 0);
        if (!request)
        {
            const DWORD winError = GetLastError();
            InternetCloseHandle(session);
            return browserFallback(wxString::Format(
                "Windows could not open the ISO URL (WinINet error %lu).",
                static_cast<unsigned long>(winError)));
        }

        DWORD statusCode = 0;
        DWORD statusSize = sizeof(statusCode);
        const bool httpOk = HttpQueryInfoW(request, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER,
            &statusCode, &statusSize, nullptr) && statusCode >= 200 && statusCode < 300;
        if (!httpOk)
        {
            InternetCloseHandle(request);
            InternetCloseHandle(session);
            return browserFallback(wxString::Format(
                "The ISO server refused the automatic download (HTTP %lu).",
                static_cast<unsigned long>(statusCode)));
        }
        // Content-Length may be absent for chunked transfers. When supplied,
        // validate the exact byte count to catch a prematurely closed socket.
        wchar_t sizeText[48] = {};
        DWORD sizeTextLength = sizeof(sizeText);
        const bool hasLength = HttpQueryInfoW(request, HTTP_QUERY_CONTENT_LENGTH,
            sizeText, &sizeTextLength, nullptr) != FALSE;
        const unsigned long long expectedBytes = hasLength
            ? _wcstoui64(sizeText, nullptr, 10) : 0;
        std::ofstream output;
        if (httpOk)
            output.open(part, std::ios::binary | std::ios::trunc);

        auto progress = std::make_unique<wxProgressDialog>("Downloading Spellcross ISO",
            czech ? "Downloading Czech Spellcross ISO..." : "Downloading English Spellcross ISO...",
            100, nullptr, wxPD_APP_MODAL | wxPD_CAN_ABORT | wxPD_AUTO_HIDE);
        bool ok = httpOk && output.is_open();
        bool cancelled = false;
        unsigned long long received = 0;
        std::vector<char> chunk(256 * 1024);
        DWORD read = 0;
        while (ok)
        {
            if (!InternetReadFile(request, chunk.data(), static_cast<DWORD>(chunk.size()), &read))
            {
                ok = false;
                break;
            }
            if (!read) break;
            output.write(chunk.data(), read);
            if (!output)
            {
                ok = false;
                break;
            }
            received += read;
            if (!progress->Pulse(wxString::Format("Downloaded %.1f MiB",
                static_cast<double>(received) / (1024.0 * 1024.0))))
            {
                ok = false;
                cancelled = true;
                break;
            }
        }
        output.close();
        progress.reset(); // release the modal window before showing fallback UI
        InternetCloseHandle(request);
        InternetCloseHandle(session);
        if (ok && hasLength && expectedBytes != received)
            ok = false;

        // A completed HTTP transfer is not proof of a valid ISO. Never pass
        // a truncated/HTML error page to the importer, or replace a cached
        // image before the new image has passed validation.
        ok = ok && validIsoFile(part);
        if (ok)
        {
            ok = MoveFileExW(part.c_str(), iso_path.c_str(),
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
        }
        if (!ok)
        {
            fs::remove(part, ec);
            if (cancelled)
                return false;
            return browserFallback(
                "The ISO transfer was incomplete or did not contain a valid "
                "ISO9660 image. The existing ISO cache was not replaced.");
        }
        return true;
#endif
    }

    struct StartupSourceRequirement
    {
        const char* key;
        const char* filename;
        const char* label;
        bool optional;
        const char* skip_key;
    };

    static bool EnsureSpellcrossSourceConfiguration(CSimpleIniA& ini,
        const std::filesystem::path& config_path,
        const std::filesystem::path& runtime_root,
        const std::filesystem::path& executable_dir,
        bool forceSourceSelection)
    {
        namespace fs = std::filesystem;

        const StartupSourceRequirement reqs[] = {
            {"common_fs", "COMMON.FS", "core graphics and definitions", false, nullptr},
            {"t11_fs", "T11.FS", "T11 terrain graphics", false, nullptr},
            {"pust_fs", "PUST.FS", "PUST terrain graphics", false, nullptr},
            {"devast_fs", "DEVAST.FS", "DEVAST terrain graphics", false, nullptr},
            {"units_fsu", "UNITS.FSU", "unit graphics", false, nullptr},
            {"texts_fs", "TEXTS.FS", "game text tables", false, nullptr},
            {"info_fs", "INFO.FS", "unit information graphics", false, nullptr},
            {"samples_fs", "SAMPLES.FS", "sound effects", true, "samples_fs_skip"},
            {"music_fs", "MUSIC.FS", "music", true, "music_fs_skip"}
        };

        // Program-side helper data ships with the release; make clean configs useful.
        if (!*ini.GetValue("DATA", "spec_data_path", ""))
            ini.SetValue("DATA", "spec_data_path", "data");
        if (!*ini.GetValue("DATA", "units_aux_data_path", ""))
            ini.SetValue("DATA", "units_aux_data_path", "data\\units.fsa");

        auto saveNow = [&]() -> bool
        {
            std::error_code saveEc;
            fs::create_directories(config_path.parent_path(), saveEc);
            if(saveEc)
                return false;
            return ini.SaveFile(config_path.wstring().c_str()) == SI_OK;
        };

        // Legacy directory config is still accepted and migrated automatically.
        const fs::path legacyData = ResolveStartupConfigPath(ini.GetValue("SPELCROS", "spell_path", ""), config_path, executable_dir);
        const fs::path legacyCd = ResolveStartupConfigPath(ini.GetValue("SPELCROS", "spellcd_path", ""), config_path, executable_dir);

        auto configuredPath = [&](const StartupSourceRequirement& req) -> fs::path
        {
            const char* value = ini.GetValue("FILES", req.key, "");
            if (value && *value)
                return ResolveStartupConfigPath(value, config_path, executable_dir);
            return {};
        };

        auto storeSource = [&](const StartupSourceRequirement& req, const fs::path& selected)
        {
            ini.SetValue("FILES", req.key, ConfigPathValue(selected, config_path, runtime_root).c_str());
            if (req.skip_key)
                ini.SetBoolValue("FILES", req.skip_key, false, nullptr, true);
        };

        auto tryLegacy = [&](const StartupSourceRequirement& req) -> fs::path
        {
            if (std::string(req.key) == "info_fs")
            {
                fs::path p = FindFileCaseInsensitive(legacyCd, req.filename);
                if (!p.empty()) return p;
                p = FindFileCaseInsensitive(legacyData / "CD", req.filename);
                if (!p.empty()) return p;
            }
            return FindFileCaseInsensitive(legacyData, req.filename);
        };

        // Seed [FILES] from old spell_path/spellcd_path where possible.
        bool migrated = false;
        for (const auto& req : reqs)
        {
            if (IsValidSourceFile(configuredPath(req), req.filename))
                continue;
            fs::path p = tryLegacy(req);
            if (IsValidSourceFile(p, req.filename))
            {
                storeSource(req, p);
                migrated = true;
            }
        }
        if (migrated && !saveNow())
        {
            wxMessageBox("The configuration could not be saved.", "Startup configuration", wxOK | wxICON_ERROR);
            return false;
        }

        auto autoDiscoverFrom = [&](const fs::path& seedDir)
        {
            if (seedDir.empty()) return;
            std::vector<fs::path> dirs = { seedDir, seedDir / "CD", seedDir.parent_path(), seedDir.parent_path() / "CD" };
            for (const auto& req : reqs)
            {
                if (IsValidSourceFile(configuredPath(req), req.filename))
                    continue;
                // Do not resurrect audio from an older edition when the new
                // source explicitly omitted an optional original archive.
                if (req.optional && req.skip_key &&
                    ini.GetBoolValue("FILES", req.skip_key, false))
                    continue;
                for (const auto& dir : dirs)
                {
                    fs::path p = FindFileCaseInsensitive(dir, req.filename);
                    if (IsValidSourceFile(p, req.filename))
                    {
                        storeSource(req, p);
                        break;
                    }
                }
            }
        };

        // Existing configured sources and release folder are discovery hints.
        autoDiscoverFrom(runtime_root);
        for (const auto& req : reqs)
        {
            const fs::path p = configuredPath(req);
            if (IsValidSourceFile(p, req.filename))
                autoDiscoverFrom(p.parent_path());
        }
        saveNow();

        // An original Spellcross installation can be supplied as a raw ISO,
        // a physical/mounted/extracted CD directory or already installed
        // archives. Never imply that we detect or mount an ISO automatically.
        bool missingRequired = false;
        for (const auto& req : reqs)
        {
            if (!req.optional && !IsValidSourceFile(configuredPath(req), req.filename))
            {
                missingRequired = true;
                break;
            }
        }

        if (missingRequired || forceSourceSelection)
        {
            // Preserve the old INSTALL.DTA decoder. Both the physical-CD and
            // raw-ISO entry points feed the same importer and config discovery.
            auto importInstaller = [&](const fs::path& installDta,
                                       spellcross_iso::Reader* iso) -> bool
            {
                // Keep every import in a fresh directory. Writing directly
                // into game_data/DATA would overwrite the previously working
                // edition before a new ISO had passed completeness checks.
                // Existing installs and their config paths remain untouched
                // until the import has been verified and committed.
                const fs::path importsRoot = runtime_root / "game_data" / "imports";
                std::error_code dirError;
                fs::create_directories(importsRoot, dirError);
                if (dirError)
                {
                    wxMessageBox("Could not create the game-data imports directory.",
                        "Spellcross game data", wxOK | wxICON_ERROR);
                    return false;
                }
                const auto stamp = std::chrono::steady_clock::now()
                    .time_since_epoch().count();
                fs::path localDataDir;
                bool created = false;
                for (unsigned attempt = 0; attempt < 64; ++attempt)
                {
                    const fs::path candidate = importsRoot /
                        ("DATA-" + std::to_string(stamp) + "-" + std::to_string(attempt));
                    created = fs::create_directory(candidate, dirError);
                    if (created)
                    {
                        localDataDir = candidate;
                        break;
                    }
                    if (dirError)
                        break;
                }
                if (!created)
                {
                    wxMessageBox("Could not create a unique directory for this game-data import.",
                        "Spellcross game data", wxOK | wxICON_ERROR);
                    return false;
                }

                // Only remove a directory created by this import attempt,
                // never an existing installed game or an earlier import.
                const auto cleanupFailedImport = [&]()
                {
                    std::error_code cleanupError;
                    fs::remove_all(localDataDir, cleanupError);
                };
                std::vector<fs::path> extracted;
                std::string importError;
                bool extractedOk = false;
                {
                    wxBusyCursor busy;
                    extractedOk = ExtractInstallDtaDataFiles(
                        installDta, localDataDir, extracted, importError);
                }
                if (!extractedOk)
                {
                    cleanupFailedImport();
                    wxMessageBox(
                        wxString("Importing INSTALL.DTA failed:\n\n") +
                        wxString::FromUTF8(importError.c_str()),
                        "Spellcross game data", wxOK | wxICON_ERROR);
                    return false;
                }

                // Sidecar resources live directly in CD /DATA, outside the
                // installer's payload. A raw ISO exposes them by directory
                // records, while a mounted/extracted CD uses normal paths.
                auto copyIsoSidecar = [&](const std::string& source,
                                          const std::string& target) -> bool
                {
                    if (!iso || !iso->HasDataFile(source))
                        return false;

                    const fs::path destination = localDataDir / target;
                    fs::path partial = destination;
                    partial += ".iso-import.partial";
                    std::string err;
                    std::error_code ec;
                    if (!iso->ExtractDataFile(source, partial, err))
                    {
                        fs::remove(partial, ec);
                        wxMessageBox(wxString("Could not import ") +
                            wxString::FromUTF8(source.c_str()) + ":\n" +
                            wxString::FromUTF8(err.c_str()),
                            "Spellcross game data", wxOK | wxICON_WARNING);
                        return false;
                    }
                    fs::remove(destination, ec);
                    ec.clear();
                    fs::rename(partial, destination, ec);
                    if (ec)
                    {
                        fs::remove(partial, ec);
                        wxMessageBox(wxString("Could not finish importing ") +
                            wxString::FromUTF8(source.c_str()) + ".",
                            "Spellcross game data", wxOK | wxICON_WARNING);
                        return false;
                    }
                    return true;
                };

                bool infoImported = false;
                if (iso)
                {
                    infoImported = copyIsoSidecar("INFO.FS", "INFO.FS");
                    if (!copyIsoSidecar("MOVIE.FS", "MOVIE.FS"))
                        copyIsoSidecar("MOVIES.FS", "MOVIE.FS");
                    copyIsoSidecar("SPEAKER.FS", "SPEAKER.FS");
                }
                else
                {
                    const fs::path cdDataDir = installDta.parent_path();
                    infoImported = CopyCdArchiveIfPresent(cdDataDir, localDataDir, "INFO.FS", "INFO.FS");
                    if (!CopyCdArchiveIfPresent(cdDataDir, localDataDir, "MOVIE.FS", "MOVIE.FS"))
                        CopyCdArchiveIfPresent(cdDataDir, localDataDir, "MOVIES.FS", "MOVIE.FS");
                    CopyCdArchiveIfPresent(cdDataDir, localDataDir, "SPEAKER.FS", "SPEAKER.FS");
                }

                // Only archives verified against THIS INSTALL.DTA may become
                // configured game sources. Files left in game_data/DATA by a
                // previous EN/CZ import are not proof of this edition.
                std::vector<fs::path> currentSources;
                for (const auto& req : reqs)
                {
                    fs::path imported;
                    for (const auto& fresh : extracted)
                    {
                        if (FileNameEquals(fresh, req.filename) &&
                            IsValidSourceFile(fresh, req.filename))
                        {
                            imported = fresh;
                            break;
                        }
                    }
                    if (imported.empty() && std::string(req.filename) == "INFO.FS" &&
                        infoImported)
                        imported = FindFileCaseInsensitive(localDataDir, req.filename);
                    if (!req.optional && !IsValidSourceFile(imported, req.filename))
                    {
                        cleanupFailedImport();
                        wxMessageBox(wxString("The selected edition did not provide ") +
                            wxString::FromUTF8(req.filename) +
                            ".\n\nThe previous installation's archives will not be substituted. "
                            "Choose a complete ISO/CD or supply the original files manually.",
                            "Incomplete Spellcross import", wxOK | wxICON_ERROR);
                        return false;
                    }
                    currentSources.push_back(imported);
                }

                for (size_t i = 0; i < currentSources.size(); ++i)
                {
                    const auto& req = reqs[i];
                    if (IsValidSourceFile(currentSources[i], req.filename))
                        storeSource(req, currentSources[i]);
                    else
                    {
                        // Never retain stale optional audio from another edition.
                        ini.SetValue("FILES", req.key, "");
                        if (req.skip_key)
                            ini.SetBoolValue("FILES", req.skip_key, true, nullptr, true);
                    }
                }
                if (!saveNow())
                {
                    cleanupFailedImport();
                    wxMessageBox("The imported paths could not be saved in config.ini.",
                        "Spellcross game data", wxOK | wxICON_ERROR);
                    return false;
                }

                wxString summary = wxString("Imported ") +
                    wxString::Format("%lu", static_cast<unsigned long>(extracted.size())) +
                    " game-data files into:\n" + wxString(localDataDir.wstring()) +
                    "\n\nYou do not need to keep the disc inserted or the ISO mounted.";
                wxMessageBox(summary, "Spellcross game data",
                    wxOK | wxICON_INFORMATION);
                return true;
            };

            for (;;)
            {
                wxArrayString options;
                options.Add("Select an ISO image file (*.iso) - no mounting needed");
                options.Add("Use a CD, mounted ISO or extracted ISO folder");
                options.Add("Use an existing Spellcross DATA folder");
                options.Add("Select individual game archives manually");
                options.Add("Download CZ ISO (Spellcross_CS.iso) and import");
                options.Add("Download EN ISO (Spellcross_EN.iso) and import");

                wxSingleChoiceDialog choice(nullptr,
                    "Spellcross needs files from your original game.\n\n"
                    "Choose how to locate them. The ISO option opens the image "
                    "directly; you do not need to extract it first.",
                    "Spellcross - game data setup", options);
                choice.SetSelection(0);
                if (choice.ShowModal() != wxID_OK)
                    return false;

                const int option = choice.GetSelection();
                if (option == 3)
                {
                    if (!forceSourceSelection)
                        break; // use existing per-file fallback for missing files
                    wxMessageBox("To switch an installed edition, select a complete "
                        "ISO/CD or DATA directory. Individual files could mix "
                        "different editions.", "Spellcross game data",
                        wxOK | wxICON_INFORMATION);
                    continue;
                }

                if (option == 0 || option == 4 || option == 5)
                {
                    fs::path imagePath;
                    if (option == 0)
                    {
                        wxFileDialog imageDialog(nullptr,
                            "Select the original Spellcross ISO image",
                            wxEmptyString, wxEmptyString,
                            "ISO images (*.iso)|*.iso|All files (*.*)|*.*",
                            wxFD_OPEN | wxFD_FILE_MUST_EXIST);
                        if (imageDialog.ShowModal() != wxID_OK)
                            continue;
                        imagePath = fs::path(imageDialog.GetPath().ToStdWstring());
                    }
                    else if (!DownloadOriginalSpellcrossIso(runtime_root,
                        option == 4, imagePath))
                    {
                        continue; // cancelled or failed: source wizard stays open
                    }

                    spellcross_iso::Reader iso;
                    std::string isoError;
                    {
                        wxBusyCursor busy;
                        if (!iso.Open(imagePath, isoError))
                        {
                            wxMessageBox(wxString::FromUTF8(isoError.c_str()) +
                                "\n\nYou can also use the mounted/extracted ISO folder option.",
                                "ISO import", wxOK | wxICON_WARNING);
                            continue;
                        }
                    }

                    const fs::path temporaryRoot = runtime_root / "game_data";
                    std::error_code stagingError;
                    fs::create_directories(temporaryRoot, stagingError);
                    if (stagingError)
                    {
                        wxMessageBox("Could not prepare the ISO import folder.",
                            "ISO import", wxOK | wxICON_ERROR);
                        continue;
                    }
                    const fs::path temporary = temporaryRoot / "INSTALL.DTA.iso-import.partial";
                    bool staged = false;
                    {
                        wxBusyCursor busy;
                        staged = iso.ExtractDataFile("INSTALL.DTA", temporary, isoError);
                    }
                    if (!staged)
                    {
                        std::error_code cleanupError;
                        fs::remove(temporary, cleanupError);
                        wxMessageBox(wxString("Cannot read INSTALL.DTA from the ISO:\n\n") +
                            wxString::FromUTF8(isoError.c_str()), "ISO import",
                            wxOK | wxICON_ERROR);
                        continue;
                    }
                    const bool imported = importInstaller(temporary, &iso);
                    std::error_code cleanupError;
                    fs::remove(temporary, cleanupError);
                    if (imported) break;
                    continue;
                }

                wxDirDialog folderDialog(nullptr,
                    option == 1
                        ? "Select the CD root, mounted ISO or extracted ISO folder (with DATA/INSTALL.DTA)"
                        : "Select the installed Spellcross DATA folder (containing COMMON.FS)",
                    wxEmptyString, wxDD_DEFAULT_STYLE | wxDD_DIR_MUST_EXIST);
                if (folderDialog.ShowModal() != wxID_OK)
                    continue;
                const fs::path selected(folderDialog.GetPath().ToStdWstring());

                if (option == 1)
                {
                    const fs::path installDta = FindInstallDtaFromCdSelection(selected);
                    if (installDta.empty())
                    {
                        wxMessageBox(
                            "INSTALL.DTA was not found in the selected folder or its DATA subfolder.\n\n"
                            "Please select the root folder of the CD/extracted ISO, "
                            "or the DATA folder itself.",
                            "Spellcross game data", wxOK | wxICON_WARNING);
                        continue;
                    }
                    if (importInstaller(installDta, nullptr))
                        break;
                    continue;
                }

                // The user can select an installed game's root or its DATA
                // directory. Select one location, then discover sibling files.
                const fs::path dataPath =
                    !FindFileCaseInsensitive(selected, "COMMON.FS").empty()
                        ? selected : selected / "DATA";
                if (FindFileCaseInsensitive(dataPath, "COMMON.FS").empty())
                {
                    wxMessageBox(
                        "COMMON.FS was not found here. Choose the installed game's "
                        "DATA folder, or the game installation root containing DATA.",
                        "Spellcross game data", wxOK | wxICON_WARNING);
                    continue;
                }
                // Selecting an installed DATA directory is an explicit choice
                // of edition. Do not keep valid entries from a prior location.
                std::vector<fs::path> selectedSources;
                bool complete = true;
                for (const auto& req : reqs)
                {
                    const fs::path candidate = FindFileCaseInsensitive(dataPath, req.filename);
                    if (!req.optional && !IsValidSourceFile(candidate, req.filename))
                    {
                        wxMessageBox(wxString("Selected folder is missing ") +
                            wxString::FromUTF8(req.filename) +
                            ". Please select a complete game DATA folder.",
                            "Incomplete Spellcross edition", wxOK | wxICON_WARNING);
                        complete = false;
                        break;
                    }
                    selectedSources.push_back(candidate);
                }
                if (!complete)
                    continue;
                for (size_t i = 0; i < selectedSources.size(); ++i)
                {
                    const auto& req = reqs[i];
                    if (IsValidSourceFile(selectedSources[i], req.filename))
                        storeSource(req, selectedSources[i]);
                    else
                    {
                        ini.SetValue("FILES", req.key, "");
                        if (req.skip_key)
                            ini.SetBoolValue("FILES", req.skip_key, true, nullptr, true);
                    }
                }
                if (!saveNow())
                {
                    wxMessageBox("Selected game data could not be saved in config.ini.",
                        "Spellcross game data", wxOK | wxICON_ERROR);
                    return false;
                }
                break;
            }
        }

        for (const auto& req : reqs)
        {
            fs::path path = configuredPath(req);
            if (IsValidSourceFile(path, req.filename))
                continue;

            const bool skipped = req.optional && req.skip_key && ini.GetBoolValue("FILES", req.skip_key, false);
            if (skipped)
                continue;

            for (;;)
            {
                const wxString fileName = wxString::FromUTF8(req.filename);
                const wxString label = wxString::FromUTF8(req.label);
                wxString message;
                if (req.optional)
                {
                    message = wxString("Optional Spellcross data file ") + fileName +
                        " is not configured or cannot be found.\n\nIt provides " + label +
                        ". Select the file now, or Cancel to continue without it.";
                }
                else
                {
                    message = wxString("Spellcross needs ") + fileName + " (" + label +
                        "), but the configured file is missing or invalid.\n\nSelect the original " +
                        fileName + " file.";
                }
                wxMessageBox(message, "Spellcross game data", wxOK | wxICON_INFORMATION);

                wxString initialDirectory;
                if (!path.empty())
                    initialDirectory = wxString(path.parent_path().wstring());

                wxFileDialog dlg(nullptr,
                    wxString("Locate ") + fileName,
                    initialDirectory,
                    fileName,
                    fileName + wxString("|") + fileName + "|All files (*.*)|*.*",
                    wxFD_OPEN | wxFD_FILE_MUST_EXIST);

                if (dlg.ShowModal() != wxID_OK)
                {
                    if (req.optional)
                    {
                        ini.SetValue("FILES", req.key, "");
                        ini.SetBoolValue("FILES", req.skip_key, true, nullptr, true);
                        if (!saveNow())
                            return false;
                        break;
                    }

                    const int retry = wxMessageBox(
                        wxString::FromUTF8(req.filename) + wxString(" is required to run Spellcross.\n\nTry again?"),
                        "Required game data", wxYES_NO | wxICON_WARNING);
                    if (retry == wxYES)
                        continue;
                    return false;
                }

                const fs::path selected = dlg.GetPath().ToStdWstring();
                if (!IsValidSourceFile(selected, req.filename))
                {
                    wxMessageBox(wxString("Please select the actual ") + wxString::FromUTF8(req.filename) + " file.",
                        "Wrong file", wxOK | wxICON_WARNING);
                    continue;
                }

                storeSource(req, selected);
                if (!saveNow())
                {
                    wxMessageBox("The selected path could not be written to config.ini.",
                        "Startup configuration", wxOK | wxICON_ERROR);
                    return false;
                }

                // One selection usually identifies the whole original DATA folder.
                // Fill any sibling archives automatically, then only ask for what is
                // genuinely still missing.
                autoDiscoverFrom(selected.parent_path());
                saveNow();
                break;
            }
        }

        // Maintain the historical directory keys for code paths that still search
        // dynamically for videos or optional assets. These are derived, not required.
        const fs::path commonPath = configuredPath(reqs[0]);
        const fs::path infoPath = configuredPath(reqs[6]);
        if (!commonPath.empty())
            ini.SetValue("SPELCROS", "spell_path", ConfigPathValue(commonPath.parent_path(), config_path, runtime_root).c_str());
        if (!infoPath.empty())
            ini.SetValue("SPELCROS", "spellcd_path", ConfigPathValue(infoPath.parent_path(), config_path, runtime_root).c_str());

        return saveNow();
    }

} // namespace

using namespace spellcross_main_detail;

bool MyApp::OnInit()
{
    // for saving PNG file (among other stuff)
    wxInitAllImageHandlers();

    // Explicit diagnostic mode bypasses config, update checks, source wizard,
    // the main window and wx timers. OnRun supplies the real process exit code.
    if (argc > 1 && wxString(argv[1]) == "--tactical-replay")
    {
        m_tactical_replay = true;
        return true;
    }

    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path startup_dir = fs::current_path(ec);
    ec.clear();
    const fs::path executable_dir = fs::path(wxStandardPaths::Get().GetExecutablePath().ToStdWstring()).parent_path();
    const fs::path runtime_root = FindRuntimeRoot(executable_dir, startup_dir);

    // All legacy current_path() lookups now have one deterministic base.
    fs::current_path(runtime_root, ec);
    if (ec)
    {
        wxMessageBox(string_format("Cannot use the runtime data folder:\n%ls\n\n%s",
            runtime_root.wstring().c_str(), ec.message().c_str()), "Startup error", wxICON_ERROR);
        return false;
    }

    spellcross_diag::Initialize(runtime_root, SPELLCROSS_VERSION_STRING);
    spellcross_diag::Log(spellcross_diag::Level::Info, "STARTUP",
        "Runtime initialized; working directory and game source resolver ready");
    config_path = FindConfigPath(executable_dir, runtime_root, startup_dir).wstring();

    // Empty/missing config.ini is valid for a fresh release. Load it when it
    // contains data, otherwise start with an empty in-memory configuration and
    // let the source wizard populate it.
    ini.SetUnicode();
    ini.Reset();
    {
        std::error_code cfgEc;
        const fs::path cfg(config_path);
        if (fs::is_regular_file(cfg, cfgEc) && !cfgEc && fs::file_size(cfg, cfgEc) > 0 && !cfgEc)
        {
            if (ini.LoadFile(config_path.c_str()) != SI_OK)
            {
                wxMessageBox(string_format("Loading configuration failed:\n%ls", config_path.c_str()),
                    "Startup error", wxICON_ERROR);
                return false;
            }
        }
        else
        {
            // Seed new source checkouts from the versioned example. Do not
            // overwrite a user's real config or copy their machine-specific
            // paths back into Git. The startup wizard will save config.ini.
            cfgEc.clear();
            const fs::path example = cfg.parent_path() / "config.example.ini";
            if (fs::is_regular_file(example, cfgEc) && !cfgEc &&
                fs::file_size(example, cfgEc) > 0 && !cfgEc &&
                ini.LoadFile(example.wstring().c_str()) != SI_OK)
            {
                wxMessageBox("Loading default configuration template failed.",
                    "Startup error", wxICON_ERROR);
                return false;
            }
        }
    }

    // Release diagnostics keep warnings and important lifecycle records.
    // Opt in to the full gameplay trace without rebuilding the executable.
    const bool verboseDiagnostics = ini.GetBoolValue("STATE", "debug_verbose", false);
    spellcross_diag::SetVerbose(verboseDiagnostics);
    wxLog::SetVerbose(verboseDiagnostics);
    if (!verboseDiagnostics)
        wxLog::SetLogLevel(wxLOG_Warning);

    // Restore the shared mode before creating any game window. Existing
    // configs without this key start fullscreen just like a fresh install.
    spellcross_window::Fullscreen() = ini.GetBoolValue("STATE", "fullscreen", true);

    // The game owns its pixel scale (100/125%) independently of Windows DPI.
    // Keep the PerMonitorV2 manifest enabled and restore all display options
    // before creating the map, main menu or strategic windows.
    {
        spellcross_display::Settings settings;
        settings.scale_percent = static_cast<int>(ini.GetLongValue("STATE", "display_scale", 125));
        settings.smooth_scaling = ini.GetBoolValue("STATE", "display_smoothing", true);
        settings.extended_ui_backgrounds = ini.GetBoolValue("STATE", "extended_ui_backgrounds", false);
        settings.brightness = static_cast<int>(ini.GetLongValue("STATE", "display_brightness", 100));
        settings.gamma = ini.GetDoubleValue("STATE", "display_gamma", 1.3);
        settings.temperature = static_cast<int>(ini.GetLongValue("STATE", "display_temperature", 6500));
        settings.advanced_rendering = ini.GetBoolValue("STATE", "advanced_rendering", false);
        settings.lighting_intensity = static_cast<int>(ini.GetLongValue("STATE","lighting_intensity",100));
        settings.directional_shadows = ini.GetBoolValue("STATE","directional_shadows",false);
        settings.original_shadows = ini.GetBoolValue("STATE","original_shadows",true);
        settings.shadow_strength = static_cast<int>(ini.GetLongValue("STATE","shadow_strength",60));
        settings.shadow_direction=static_cast<int>(ini.GetLongValue("STATE","shadow_direction",0));
        settings.shadow_length=static_cast<int>(ini.GetLongValue("STATE","shadow_length",100));
        settings.shadow_softness=static_cast<int>(ini.GetLongValue("STATE","shadow_softness",33));
        settings.contact_shadows=ini.GetBoolValue("STATE","contact_shadows",true);
        settings.atmosphere=static_cast<int>(ini.GetLongValue("STATE","atmosphere",0));
        settings.atmosphere_intensity=static_cast<int>(ini.GetLongValue("STATE","atmosphere_intensity",45));
        settings.atmosphere_v2=ini.GetBoolValue("STATE","atmosphere_v2",false);
        settings.ambient_occlusion=ini.GetBoolValue("STATE","ambient_occlusion",false);
        settings.ambient_intensity=static_cast<int>(ini.GetLongValue("STATE","ambient_intensity",55));
        settings.ambient_radius=static_cast<int>(ini.GetLongValue("STATE","ambient_radius",8));
        settings.post_bloom=static_cast<int>(ini.GetLongValue("STATE","post_bloom",0));
        settings.post_contrast=static_cast<int>(ini.GetLongValue("STATE","post_contrast",0));
        settings.post_vignette=static_cast<int>(ini.GetLongValue("STATE","post_vignette",0));
        settings.post_grain=static_cast<int>(ini.GetLongValue("STATE","post_grain",0));
        settings.procedural_materials = ini.GetBoolValue("STATE", "procedural_materials", false);
        settings.material_v2=ini.GetBoolValue("STATE","material_v2",false);
        settings.material_intensity=static_cast<int>(ini.GetLongValue("STATE","material_intensity",100));
        settings.animated_water=ini.GetBoolValue("STATE","animated_water",false);
        settings.water_v2=ini.GetBoolValue("STATE","water_v2",false);
        settings.water_intensity=static_cast<int>(ini.GetLongValue("STATE","water_intensity",60));
        settings.procedural_upscaling = ini.GetBoolValue("STATE", "procedural_upscaling", false);
        // Migrate old opt-in configurations once; later explicit choices are respected.
        settings.gpu_acceleration = spellcross_display::GpuAccelerationForConfig(
            ini.GetBoolValue("STATE","gpu_acceleration_default_v2",false),
            ini.GetBoolValue("STATE","gpu_acceleration",spellcross_display::DefaultGpuAcceleration));
#ifdef _WIN32
        // Keep both keys consistent if the source wizard saves the INI during startup.
        ini.SetBoolValue("STATE","gpu_acceleration",settings.gpu_acceleration);
        ini.SetBoolValue("STATE","gpu_acceleration_default_v2",true);
#endif
        settings.tactical_filter = static_cast<int>(ini.GetLongValue("STATE", "tactical_filter", 0));
        settings.tactical_dedither = ini.GetBoolValue("STATE", "tactical_dedither", false);
        settings.tactical_sharpen = static_cast<int>(ini.GetLongValue("STATE", "tactical_sharpen", 0));
        spellcross_display::Set(settings);
    }

    // Resolve/repair the external Spellcross data sources on the UI thread
    // before FormLoader starts. Required archives are requested individually;
    // optional audio sources can be skipped and that choice is remembered.
    // Existing valid archive paths normally skip the setup wizard. Launch
    // Spellcross.exe --select-game-data to switch CZ/EN without editing INI.
    bool forceSourceSelection = false;
    for (int i = 1; i < argc; ++i)
        if (wxString(argv[i]) == "--select-game-data")
            forceSourceSelection = true;
    if (!EnsureSpellcrossSourceConfiguration(ini, fs::path(config_path),
        runtime_root, executable_dir, forceSourceSelection))
        return false;

    // --- try load Spellcross data
    FormLoader* form_loader = new FormLoader(NULL, spell_data, config_path);
    bool data_ok = form_loader->ShowModal();
    delete form_loader;
    if(!data_ok)
    {
        wxMessageBox("Loading Spellcross data failed!\nPossibly incorrect game paths in ''config.ini''?","Error",wxICON_ERROR);
        return(false);
    }

    // Use the retail edition identified from JEDNOTKY.DEF, never OS locale.
    // Separate ISO imports can therefore use independent UI languages.
    spellcross_ui_locale::SetLanguageFromEdition(
        spell_data && spell_data->units && spell_data->units->IsEnglish());

    // Check GitHub on startup once retail CZ/EN language has been detected.
    // A checkbox can disable startup offers permanently without disabling
    // manual downloads from Help > About. Network failures never block play.
#ifdef __WXMSW__
    bool skipUpdateCheck = false;
    for (int i = 1; i < argc; ++i)
        if (wxString(argv[i]) == "--no-update-check")
            skipUpdateCheck = true;
    if (!skipUpdateCheck && !ini.GetBoolValue("STATE", "suppress_update_prompt", false))
    {
        std::string latestTag, updateError;
        if (spellcross_update::FetchLatestReleaseTag(latestTag, updateError))
        {
            bool comparable = false;
            const int comparison = spellcross_release::CompareVersions(
                SPELLCROSS_RELEASE_LABEL, latestTag, comparable);
            if (comparable && comparison < 0)
            {
                wxRichMessageDialog offer(nullptr,
                    spellcross_ui_locale::Tr("updates.startup_new",
                        "A newer Spellcross Reloaded build is available: ") +
                        wxString::FromUTF8(latestTag.c_str()) +
                        "\n" + spellcross_ui_locale::Tr("updates.startup_installed",
                            "Installed: ") + spellcross_app::VersionLabel() +
                        "\n\n" + spellcross_ui_locale::Tr("updates.startup_question",
                            "Download the complete new version and launch its installer? "
                            "You can also update later from Help > About."),
                    spellcross_ui_locale::Tr("updates.dialog_title", "Spellcross Reloaded update"),
                    wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION);
                offer.SetYesNoLabels(
                    spellcross_ui_locale::Tr("updates.install", "Download"),
                    spellcross_ui_locale::Tr("updates.later", "Not now"));
                offer.ShowCheckBox(spellcross_ui_locale::Tr(
                    "updates.dont_ask", "Do not show this update offer again"));
                const int decision = offer.ShowModal();
                if (offer.IsCheckBoxChecked())
                {
                    ini.SetBoolValue("STATE", "suppress_update_prompt", true);
                    if (ini.SaveFile(config_path.c_str()) != SI_OK)
                        spellcross_diag::Log(spellcross_diag::Level::Warning, "UPDATE",
                            "Could not save the user's startup update preference");
                }
                if (decision == wxID_YES)
                {
                    std::string launchError;
                    if (spellcross_update::DownloadAndLaunchFullRelease(
                        latestTag, nullptr, launchError))
                        return false; // WinRAR SFX opens its folder selector, game exits.
                    wxMessageBox(
                        spellcross_ui_locale::Tr("updates.launch_failed_continue",
                            "The download or installer launch failed. The current game will continue.") +
                            "\n" + wxString::FromUTF8(launchError.c_str()),
                        spellcross_ui_locale::Tr("updates.launch_title", "Update could not start"),
                        wxOK | wxICON_WARNING);
                }
            }
        }
        else
        {
            spellcross_diag::Log(spellcross_diag::Level::Info, "UPDATE",
                "Startup full-release check unavailable; continuing offline");
        }
    }
#endif


        // --- restore the last tactical map only when the saved path is still valid.
    // A fresh/portable config intentionally starts without one and should land
    // cleanly in the main menu instead of showing a bogus map-load error.
    spellcross_autodeploy::SetEnabled(ini.GetBoolValue("STATE", "autodeploy", false));
    spellcross_tactical::movement::Set(false, spellcross_tactical::movement::FromConfig(
        ini.GetLongValue("STATE", "movement_alliance", 2)));
    spellcross_tactical::movement::Set(true, spellcross_tactical::movement::FromConfig(
        ini.GetLongValue("STATE", "movement_other_side", 2)));
    wstring map_path = char2wstring(ini.GetValue("STATE","last_map",""));
    spell_map = new SpellMap();
    spell_map->SetReactionFireMode(
        ini.GetLongValue("STATE", "reaction_fire_mode", 1) == 1 ?
        spellcross_tactical::ReactionFireMode::Enhanced :
        spellcross_tactical::ReactionFireMode::Original);
	spell_map->SetBoxSelectionEnabled(
		ini.GetBoolValue("STATE", "experimental_box_selection",
			spellcross_tactical::BOX_SELECTION_ENABLED_BY_DEFAULT));
    int startupDifficulty = std::clamp((int)ini.GetLongValue("STATE", "game_difficulty", 1), 0, 2);
    if (spell_data && spell_data->units && spell_data->units->IsEnglish() &&
        startupDifficulty == (int)SpellMap::GameDifficulty::EASY)
        startupDifficulty = (int)SpellMap::GameDifficulty::NORMAL;
    spell_map->SetGameDifficulty((SpellMap::GameDifficulty)startupDifficulty);
    if(!map_path.empty())
    {
        std::error_code mapEc;
        if(std::filesystem::is_regular_file(std::filesystem::path(map_path), mapEc) && !mapEc)
        {
            if(spell_map->Load(map_path,spell_data))
                wxMessageBox(string_format("Loading Spellcross map file failed with error:\n%s",spell_map->GetLastError().c_str()),"Error",wxICON_ERROR);
        }
        else
        {
            ini.SetValue("STATE", "last_map", "");
        }
    }
    spell_map->SetGamma(spellcross_display::Current().gamma);

    // sound effects/midi volumes. Both subsystems remain valid in silent mode.
    if (spell_data->sounds && spell_data->sounds->channels)
        spell_data->sounds->channels->SetVolume(0.01*ini.GetLongValue("STATE","sound_volume",50));
    if (spell_data->midi)
        spell_data->midi->SetVolume(0.01*ini.GetLongValue("STATE","music_volume",100));

    // play default MIDI (a no-op when MUSIC.FS was intentionally skipped)
    string midi_name = ini.GetValue("STATE","default_midi","");
    if (spell_data->midi) {
        spell_data->midi->SetLegacyMusic(midi_name);
        spell_data->midi->SetCdMode(ini.GetBoolValue("STATE", "original_cd_music", true));
        spell_data->midi->SetOriginalContext("menu", "MUS00");
        if (!spell_data->midi->IsCdMode() && !midi_name.empty())
            spell_data->midi->Play(midi_name);
    }

    // default window size
    int win_x_size = ini.GetLongValue("STATE","win_x_size",1600);
    int win_y_size = ini.GetLongValue("STATE","win_y_size",1000);
    bool win_maximize = ini.GetBoolValue("STATE","win_maximize",false);

    // limit to screen size
    int disp_x_size;
    int disp_y_size;
    wxDisplaySize(&disp_x_size,&disp_y_size);
    win_x_size = (std::min)(win_x_size,disp_x_size);
    win_y_size = (std::min)(win_y_size,disp_y_size);
                
    // --- run main form    
    // main window frame
    MainFrame* frame = new MainFrame(spell_map, spell_data);
    frame->SetSize(win_x_size,win_y_size);
    if(win_maximize)
        frame->Maximize();

    // set icon
    wxIcon appIcon;
    appIcon.LoadFile("IDI_ICON2",wxBITMAP_TYPE_ICO_RESOURCE);
    if(appIcon.IsOk())
        frame->SetIcon(appIcon);

    frame->Center();
    // Start in the real main menu, not with the tactical map visible behind it.
    // MainFrame stays alive as the application/campaign controller but is only
    // shown when a tactical mission is actually entered.
    frame->Show(false);
    return(true);
}
int MyApp::OnRun()
{
    if (!m_tactical_replay) return wxApp::OnRun();
    std::vector<std::wstring> args;
    for (int i = 2; i < argc; ++i)
        args.push_back(wxString(argv[i]).ToStdWstring());
    return RunTacticalReplay(args);
}

int MyApp::OnExit()
{
    if (m_tactical_replay) return wxApp::OnExit();
    // OnInit can now legitimately stop during the first-run source wizard, so
    // keep shutdown safe even when game objects have not been created yet.
    if (spell_map)
    {
        ini.SetValue("STATE","last_map",wstring2string(spell_map->GetTopPath()).c_str());
        ini.SetLongValue("STATE", "game_difficulty", (long)spell_map->GetGameDifficulty());
        ini.SetLongValue("STATE", "reaction_fire_mode",
            (long)spell_map->GetReactionFireMode());
		ini.SetBoolValue("STATE", "experimental_box_selection", spell_map->IsBoxSelectionEnabled());
    }

    // User preference, deliberately independent of campaign saves.
    ini.SetBoolValue("STATE", "autodeploy", spellcross_autodeploy::Enabled());
    ini.SetLongValue("STATE", "movement_alliance", static_cast<long>(spellcross_tactical::movement::Current(false)));
    ini.SetLongValue("STATE", "movement_other_side", static_cast<long>(spellcross_tactical::movement::Current(true)));

    // store sound/midi volumes
    if (spell_data && spell_data->sounds && spell_data->sounds->channels)
        ini.SetLongValue("STATE", "sound_volume", 100.0*spell_data->sounds->channels->GetVolume());
    if (spell_data && spell_data->midi) {
        ini.SetLongValue("STATE", "music_volume", 100.0*spell_data->midi->GetVolume());
        ini.SetBoolValue("STATE", "original_cd_music", spell_data->midi->IsCdMode());
    }

    // Persist display settings outside campaign saves: same visual preferences
    // apply on every tactical map and strategic chapter.
    ini.SetBoolValue("STATE", "fullscreen", spellcross_window::Fullscreen());
    const auto& screen = spellcross_display::Current();
    ini.SetLongValue("STATE", "display_scale", screen.scale_percent);
    ini.SetBoolValue("STATE", "display_smoothing", screen.smooth_scaling);
    ini.SetBoolValue("STATE", "extended_ui_backgrounds", screen.extended_ui_backgrounds);
    ini.SetLongValue("STATE", "display_brightness", screen.brightness);
    ini.SetDoubleValue("STATE", "display_gamma", screen.gamma);
    ini.SetLongValue("STATE", "display_temperature", screen.temperature);
    ini.SetBoolValue("STATE", "advanced_rendering", screen.advanced_rendering);
    ini.SetLongValue("STATE","lighting_intensity",screen.lighting_intensity);
    ini.SetBoolValue("STATE","directional_shadows",screen.directional_shadows);
    ini.SetBoolValue("STATE","original_shadows",screen.original_shadows);
    ini.SetLongValue("STATE","shadow_strength",screen.shadow_strength);
    ini.SetLongValue("STATE","shadow_direction",screen.shadow_direction);
    ini.SetLongValue("STATE","shadow_length",screen.shadow_length);
    ini.SetLongValue("STATE","shadow_softness",screen.shadow_softness);
    ini.SetBoolValue("STATE","contact_shadows",screen.contact_shadows);
    ini.SetLongValue("STATE","atmosphere",screen.atmosphere);
    ini.SetLongValue("STATE","atmosphere_intensity",screen.atmosphere_intensity);
    ini.SetBoolValue("STATE","atmosphere_v2",screen.atmosphere_v2);
    ini.SetBoolValue("STATE","ambient_occlusion",screen.ambient_occlusion);
    ini.SetLongValue("STATE","ambient_intensity",screen.ambient_intensity);
    ini.SetLongValue("STATE","ambient_radius",screen.ambient_radius);
    ini.SetLongValue("STATE","post_bloom",screen.post_bloom);
    ini.SetLongValue("STATE","post_contrast",screen.post_contrast);
    ini.SetLongValue("STATE","post_vignette",screen.post_vignette);
    ini.SetLongValue("STATE","post_grain",screen.post_grain);
    ini.SetBoolValue("STATE", "procedural_materials", screen.procedural_materials);
    ini.SetBoolValue("STATE","material_v2",screen.material_v2);
    ini.SetLongValue("STATE","material_intensity",screen.material_intensity);
    ini.SetBoolValue("STATE","animated_water",screen.animated_water);
    ini.SetBoolValue("STATE","water_v2",screen.water_v2);
    ini.SetLongValue("STATE","water_intensity",screen.water_intensity);
    ini.SetBoolValue("STATE", "procedural_upscaling", screen.procedural_upscaling);
    ini.SetBoolValue("STATE","gpu_acceleration",screen.gpu_acceleration);
#ifdef _WIN32
    ini.SetBoolValue("STATE","gpu_acceleration_default_v2",true);
#endif
    ini.SetLongValue("STATE", "tactical_filter", screen.tactical_filter);
    ini.SetBoolValue("STATE", "tactical_dedither", screen.tactical_dedither);
    ini.SetLongValue("STATE", "tactical_sharpen", screen.tactical_sharpen);

    // save INI
    if (!config_path.empty())
        ini.SaveFile(config_path.c_str());

    // loose map/data (both may still be null after an aborted first run)
    delete spell_map;
    spell_map = nullptr;
    delete spell_data;
    spell_data = nullptr;
    // Clean-exit marker belongs after teardown, not before wxApp::OnExit.
    spellcross_diag::CleanExit();
    return(0);
}

