//=============================================================================
// Unsorted Spellcross data handling routines.
// 
// This code is part of Spellcross Map Editor project.
// (c) 2021-2022, Stanislav Maslan, s.maslan@seznam.cz
// Distributed under MIT license, https://opensource.org/licenses/MIT.
//=============================================================================
#include "spellcross.h"
#include "sprites.h"
#include "fs_archive.h"
#include "fsu_archive.h"
#include "spell_units.h"
#include "LZ_spell.h"
#include "spell_texts.h"
#include "other.h"
#include "map.h"
#include "native_pak/campaign.hpp"
#include "native_pak/fsu.hpp"
#include "native_pak/engine_font.hpp"
#include "native_pak/engine_campaign.hpp"
#include "native_pak/units.hpp"
#include <memory>

#include <fstream>
#include <string>
#include <vector>
#include <stdexcept>
#include <regex>
#include <filesystem>
#include <algorithm>
#include <cstring>


//using namespace std;


//=============================================================================
// class SpellDEF - DEF files parser
//=============================================================================
SpellDefCmd::SpellDefCmd(std::string command, std::string params, std::string comment)
{
	name = command;
	this->comment = comment;
	this->full_command = command + "(" + params + ")";
	// split parameters
	std::regex regexz(",");
	parameters = new vector<std::string>(std::sregex_token_iterator(params.begin(), params.end(), regexz, -1), std::sregex_token_iterator());
	// cleanup params if empty
	if(params.empty())
		parameters->clear();
}
SpellDefCmd::SpellDefCmd(std::string command, std::vector<std::string> args)
{
    name=std::move(command);
    full_command=name+"(";
    for(std::size_t i=0;i<args.size();++i){
        if(i)full_command+=",";
        full_command+=args[i];
    }
    full_command+=")";
    parameters=new std::vector<std::string>(std::move(args));
}
SpellDefCmd::~SpellDefCmd()
{	
	parameters->clear();
	delete parameters;
}

// --- section of DEF file
SpellDefSection::SpellDefSection()
{
}
SpellDefSection::~SpellDefSection()
{
	for(unsigned k = 0; k < list.size(); k++)
		delete list[k];
	list.clear();
}
// get section items count
int SpellDefSection::Size()
{
	return(list.size());
}
// add item
void SpellDefSection::Add(SpellDefCmd *cmd)
{
	list.push_back(cmd);
}
// get item
SpellDefCmd* SpellDefSection::operator[](int index)
{
	if(index < 0 || index > list.size())
		return(NULL);
	return(list[index]);
}
// get all sections
vector<SpellDefCmd*>& SpellDefSection::GetData()
{
	return(list);
}



// construct from file
SpellDEF::SpellDEF(wstring &path)
{
	// try open file
	ifstream fr(path.c_str(), ios::in | ios::binary | ios::ate);
	if (!fr.is_open())
		throw runtime_error("Cannot open DEF file!");

	// read to local buffer and close
	streampos flen = fr.tellg();
	fr.seekg(0);
	data.resize(flen);
	fr.read(data.data(), flen);
	fr.close();
}
// construct from data buffer
SpellDEF::SpellDEF(uint8_t* data, int size)
{
	this->data.resize(size);
	std::memcpy((void*)this->data.data(), (void*)data, size);
}
// construct from string
SpellDEF::SpellDEF(string str)
{
	data = str;
}
// Construct directly from ordered native commands. Convert UTF-8 argument
// strings at the boundary because existing mission logic expects CP895.
SpellDEF::SpellDEF(const std::vector<sc::native_pak::ScriptRecord>& records)
    : native_script(true)
{
    std::vector<std::size_t> stack;
    for(const auto& record:records){
        if(record.kind=="unknown")
            throw std::runtime_error("Unmapped native mission syntax at line "+std::to_string(record.line));
        if(record.kind=="block"){
            NativeSection section;
            section.header=record.name;
            if(!record.args.empty()){
                section.header+="(";
                for(std::size_t i=0;i<record.args.size();++i){
                    if(i)section.header+=",";
                    section.header+=record.args[i];
                }
                section.header+=")";
            }
            stack.push_back(native_sections.size());
            native_sections.push_back(std::move(section));
        }else if(record.kind=="end"){
            if(stack.empty())throw std::runtime_error("Invalid native mission block");
            stack.pop_back();
        }else if(record.kind=="call"){
            if(stack.empty())throw std::runtime_error("Native mission command outside section");
            std::vector<std::string> args;
            args.reserve(record.args.size());
            for(const auto& arg:record.args){
                auto wide=wxString::FromUTF8(arg.data(),arg.size());
                if(!arg.empty()&&wide.empty())throw std::runtime_error("Invalid native mission UTF-8");
                args.push_back(wstring2stringCP895(wide.ToStdWstring()));
            }
            native_sections[stack.back()].calls.emplace_back(record.name,std::move(args));
        }
    }
    if(!stack.empty())throw std::runtime_error("Unclosed native mission section");
}
// destroy
SpellDEF::~SpellDEF()
{
	data.clear();
}

// returns vector of commands in given section
SpellDefSection *SpellDEF::GetSection(std::string section)
{
    if(native_script){
        for(const auto& entry:native_sections)if(entry.header==section){
            auto result=std::make_unique<SpellDefSection>();
            for(const auto& call:entry.calls){
                auto cmd=std::make_unique<SpellDefCmd>(call.first,call.second);
                result->Add(cmd.get());cmd.release();
            }
            return result.release();
        }
        return nullptr;
    }
	//vector<SpellDefCmd*> cmd_list;
	SpellDefSection *sec_data = new SpellDefSection();
	
	std::string data = std::string(this->data);
	
	// get first occurence of key
	auto sec_pos = data.find(section.c_str());
	if(sec_pos == std::string::npos)
	{
		// not found - return empty
		delete sec_data;
		return(NULL);
	}
	data = data.substr(sec_pos);
	
	if(section.find("(") != std::string::npos)
		section = section.replace(section.find("("), 1, "\\(");
	if (section.find(")") != std::string::npos)
		section = section.replace(section.find(")"), 1, "\\)");
	
	// look for entire section
	regex secexp(".*" + section + " +\\{([^\\}]+)");
	smatch match;
	std::regex_search(data, match, secexp);
	if(match.size() < 2)
	{
		// failed
		delete sec_data;
		return(NULL);
	}

	// found
	std::string sectxt = match[1];
		
	while (1)
	{
		std::regex cmdexp("(.*\\r*\\n*) *([a-zA-Z]+)\\(([^\\)]*)\\)\\r*?\\n*?");
		std::regex_search(sectxt, match, cmdexp);
		if(match.size() != 4)
		{
			return(sec_data);
		}
		
		// parse command data
		SpellDefCmd* cmd = new SpellDefCmd(match[2], match[3], match[1]);		
		// store to list		
		sec_data->Add(cmd);

		// continue
		sectxt = match.suffix();
	}

	return(sec_data);
}


//=============================================================================
// spellcross class lists parser
//=============================================================================
// parse spellcross class DEF files
//  text - DEF file content
//  regexp_head - regexp header to parse out single record of the DEF
//  reg_index_item - <0 to put records as they goes, >=0 to pick regexpt captured item to be used as result position number
SpellClassFile::SpellClassFile(string text,string regexp_head,int reg_index_item)
{
	// skip comments
	size_t start_pos = 0;
	auto ss = stringstream{text};
	for(std::string line; getline(ss,line,'\n');)
	{
		if(line.empty() || line[0] != ';')
		{
			start_pos = ss.tellg();
			break;
		}
	}
	
	int max_id = 0;	
	if(start_pos != string::npos)
	{
		text = text.substr(start_pos);
		regex secexp(regexp_head);
		do {
			smatch match;
			std::regex_search(text,match,secexp);
			if(match.size() < 2)
				break;
			int head_count = match.size();

			SpellClassFileRec cls;
			// strore header items
			for(int k = 1; k < head_count-1; k++)
				cls.head.push_back(match[k].str());
			
			// parse data
			auto ss = stringstream{match[head_count-1]};
			int first = true;
			for(std::string line; getline(ss,line,'\n');)
			{
				if(!line.empty() && line[0] == ';')
					continue; // still comment
				auto cr = line.find('\r');
				if(cr != string::npos)
					line.resize(cr);
				if(line.empty())
					break;
				cls.items.push_back(line);
			}
			// place class to proper ID position
			if(reg_index_item >= 0)
			{
				cls.index = std::stoi(cls.head[reg_index_item]);
				max_id = (std::max)(max_id,cls.index);
				list.resize(max_id+1);
				list[cls.index] = cls;
			}
			else
			{
				cls.index = -1;
				list.push_back(cls);
			}

			text = match.suffix();
		} while(true);
	}	
}

//=============================================================================
// multilingual 
//=============================================================================
SpellStringTableRec::SpellStringTableRec(string label,string raw,wstring text)
{
	this->label = label;
	this->raw = raw;
	this->text = text;
}

SpellStringTable::SpellStringTable(FSarchive* fs,string name)
{
	vector<string> lang_list = {"CZ","ENG","PL","IT"};
	for(auto& lang_tag : lang_list)
	{
		lang = lang_tag;
		raw_text = fs->GetFile((name + "." + lang_tag).c_str());
		if(!raw_text.empty())
			break;
	}
	if(raw_text.empty())
		throw std::runtime_error("Cannot find stringtable file!");

	// try parse
    // Some retail tables (notably Italian SPECOBJ.IT) start directly with
    // the first record. SpellClassFile otherwise skips it as an introductory
    // comment and drops its following value. A leading empty line bypasses
    // preamble skipping only when the file already begins with a record header.
    const std::regex firstRecord(name == "SPECOBJ"
        ? ";\\s*SOAx_[0-9]+[ \\t]*\\r?\\n"
        : ";\\s*typ[ \\t]*[0-9]+[ \\t]*\\r?\\n");
    const bool startsWithRecord = std::regex_search(raw_text, firstRecord,
        std::regex_constants::match_continuous);
    SpellClassFile strtable(startsWithRecord ? "\n" + raw_text : raw_text,
        ";\\s*([^\\r^\\n]+)\\r?\\n?([^;]+)");
	
	list.reserve(strtable.list.size());
	for(auto & rec : strtable.list)
	{
		if(rec.head.empty() || rec.items.empty())
			throw std::runtime_error("Invalid string table data!");

		// decode
		string &raw = rec.items[0];
		wstring text = L"";
		if(lang.compare("CZ") == 0)
			text = char2wstringCP895(raw.c_str());
		else if(lang.compare("ENG") == 0)
			text = char2wstring(raw.c_str());
		else if(lang.compare("PL") == 0)
			text = char2wstringCP1250(raw.c_str());
        else if(lang.compare("IT") == 0)
            text = char2wstringCP1252(raw.c_str());

		// store to list
		list.emplace_back(rec.head[0],raw,text);		
	}	
}

string &SpellStringTable::GetRaw()
{
	return(raw_text);
}







//=============================================================================
// class SpellData
//=============================================================================

static SpellDataFiles BuildLegacySpellDataFiles(const std::wstring& data_path, const std::wstring& cd_data_path)
{
	SpellDataFiles files;
	files.data_root = data_path;
	files.cd_root = cd_data_path;
	const std::filesystem::path data(data_path);
	const std::filesystem::path cd(cd_data_path);
	files.common_fs = (data / "COMMON.FS").wstring();
	files.terrain_t11_fs = (data / "T11.FS").wstring();
	files.terrain_pust_fs = (data / "PUST.FS").wstring();
	files.terrain_devast_fs = (data / "DEVAST.FS").wstring();
	files.units_fsu = (data / "UNITS.FSU").wstring();
	files.texts_fs = (data / "TEXTS.FS").wstring();
	files.samples_fs = (data / "SAMPLES.FS").wstring();
	files.music_fs = (data / "MUSIC.FS").wstring();
	files.info_fs = (cd / "INFO.FS").wstring();
	return files;
}

// Original retail language resources are independent positional text tables in
// COMMON.FS, not Reloaded-authored translations. Keep their original 8-bit
// spelling (DOS CP895); convert only at wx rendering boundaries.
static std::vector<std::string> ParseOriginalLanguageLines(const uint8_t* data, int length)
{
	std::vector<std::string> lines;
	if (!data || length <= 0 || length > 65536)
		return lines;

	std::string current;
	const auto flush = [&]()
	{
		// Comments beginning with ';' annotate blocks/IDs in BUTTONS, OTHER,
		// HODNOSTI, MOSTY, MURY, SPECOBJ etc. They are NOT display entries.
		const auto first = current.find_first_not_of(" \t");
		if (first != std::string::npos && current[first] != ';')
			lines.push_back(current);
		current.clear();
	};
	for (int i = 0; i < length; ++i)
	{
		const uint8_t ch = data[i];
		if (ch == 0x1A) // optional DOS EOF, notably UNITS.CZ/MESIACE.CZ
		{
			flush();
			break;
		}
		if (ch == '\r' || ch == '\n')
		{
			flush();
			if (ch == '\r' && i + 1 < length && data[i + 1] == '\n')
				++i;
		}
		else
			current.push_back(static_cast<char>(ch));
	}
	if (!current.empty())
		flush();
	return lines;
}

static bool ApplyOriginalUnitNames(SpellUnits* units, const std::vector<std::string>& names)
{
	if (!units)
		return false;
	auto& records = units->GetUnits();
	// Never partly overwrite definitions if the table is incomplete, shifted
	// or contains names larger than the game's 28-byte record name field.
	if (names.size() != records.size())
		return false;
	for (size_t i = 0; i < names.size(); ++i)
		if (!records[i] || names[i].empty() ||
			names[i].size() >= sizeof(records[i]->name) ||
			names[i].find('\0') != std::string::npos)
			return false;
	for (size_t i = 0; i < names.size(); ++i)
	{
		std::memset(records[i]->name, 0, sizeof(records[i]->name));
		std::memcpy(records[i]->name, names[i].data(), names[i].size());
	}
	return true;
}

std::string SpellData::GetOriginalText(const char* resource_stem, size_t index) const
{
	if (!resource_stem)
		return {};
	const auto it = original_language_tables.find(resource_stem);
	if (it == original_language_tables.end() || index >= it->second.size())
		return {};
	return it->second[index]; // original CP895 bytes
}

static std::filesystem::path FindOriginalMusicDirectory()
{
	auto musicDir = std::filesystem::current_path() / "data" / "music";
	std::error_code musicEc;
	if (!std::filesystem::is_directory(musicDir, musicEc)) {
		auto root = std::filesystem::current_path();
		// Development builds may run from nested build directories.
		for (int depth = 0; depth < 6; ++depth) {
			auto candidate = root / "packaging" / "music";
			musicEc.clear();
			if (std::filesystem::is_directory(candidate, musicEc)) {
				musicDir = candidate;
				break;
			}
			auto parent = root.parent_path();
			if (parent == root || parent.empty()) break;
			root = parent;
		}
	}
	return musicDir;
}

SpellData::SpellData(wstring &data_path,wstring& cd_data_path,wstring& spec_path,std::function<void(std::string)> status_list,std::function<void(std::string)> status_item)
	: SpellData(BuildLegacySpellDataFiles(data_path, cd_data_path), spec_path, status_list, status_item)
{
}

SpellData::SpellData(const SpellDataFiles& files,wstring& spec_path,std::function<void(std::string)> status_list,std::function<void(std::string)> status_item,std::function<void(size_t,size_t)> status_progress)
{
	const std::wstring data_path = !files.data_root.empty() ? files.data_root : std::filesystem::path(files.common_fs).parent_path().wstring();
	const std::wstring cd_data_path = !files.cd_root.empty() ? files.cd_root : std::filesystem::path(files.info_fs).parent_path().wstring();
	std::memset(map_pal, 0, sizeof(map_pal));
	std::memset(strategy_pal, 0, sizeof(strategy_pal));

	font = NULL;
	font7 = NULL;
	units = NULL;
	units_fsu = NULL;
	info = NULL;
	sounds = NULL;
	midi = NULL;
	texts = NULL;
	L2_classes = NULL;
	unit_bonuses = NULL;		
	common_fs = NULL;
	terrain_fs = NULL;
	videos = NULL;

	// store data paths for dynamic loading
	this->data_path = data_path;
	this->cd_data_path = cd_data_path;

	// ensure persistent temp folder for extracted FS contents
	const std::filesystem::path temp_root = std::filesystem::current_path() / "temp";

	uint8_t* data;
	int size;
	
	// store path
	spell_data_root = data_path;

	// load COMMON.FS
	if(status_list)
		status_list("Loading COMMON.FS archive...");	
	wstring common_path = files.common_fs;
	try{
		common_fs = new FSarchive(common_path,FSarchive::Options::DELZ_ALL);
	}catch(const runtime_error& error){
		Release();
		if(status_list)
			status_list(" - failed!");
		throw runtime_error(string_format("Loading COMMON.FS archive failed (%s)!",error.what()));
	}
		
	// export COMMON.FS to temp folder (append-only)
	if(status_list)
		status_list("Exporting COMMON.FS to temp cache...");
	if(common_fs->DumpToFolder(temp_root, true, true, true))
	{
		Release();
		if(status_list)
			status_list(" - export failed!");
		throw runtime_error("Caching COMMON.FS contents to temp folder failed!");
	}

	// load sound stuff
	if(status_list)
		status_list("Loading sound samples...");
	try{
		sounds = new SpellSounds(common_fs,files.samples_fs,16,status_list,status_item,status_progress);
	}catch(const runtime_error& error) {
		Release();
		if(status_list)
			status_list(" - failed!");
		throw runtime_error(string_format("Loading sound samples filed (%s)!",error.what()));
	}

	// load MIDI stuff
	if(status_list)
		status_list("Loading MIDI files...");
	try {
		midi = new SpellMIDI(files.music_fs,status_list,status_item,status_progress);
		midi->ConfigureOriginalMusic(common_fs, FindOriginalMusicDirectory());
	}
	catch(const runtime_error& error) {
		Release();
		if(status_list)
			status_list(" - failed!");
		throw runtime_error(string_format("Loading MIDI files (%s)!",error.what()));
	}
	
	// load L2 object classes stuff
	if(status_list)
		status_list("Loading destructible object classes...");
	try{
		L2_classes = new SpellL2classes(common_fs,sounds,status_list,status_item);
	}catch(const runtime_error& error) {
		Release();
		if(status_list)
			status_list(" - failed!");
		throw runtime_error(string_format("Loading destructible object classes failed (%s)!",error.what()));
	}

	// load unit bonuses BONUSES.DEF
	if(status_list)
		status_list("Loading unit experience bonuses...");
	try{
		string bonus_def = common_fs->GetFile("BONUSES.DEF");
		unit_bonuses = new UnitBonuses(bonus_def);
	}catch(const runtime_error& error) {
		Release();
		if(status_list)
			status_list(" - failed!");
		throw runtime_error(string_format("Loading unit bonuses failed (%s)!",error.what()));
	}

	// load UNITS.PAL palette chunk for maps
	if(status_list)
		status_list("Loading palette files...");
	if(common_fs->GetFile("UNITS.PAL",&data,&size) || size != 96*3)
	{
		Release();
		if(status_list)
			status_list(" - missing UNITS.PAL!");
		throw runtime_error("UNITS.PAL not found in COMMON.FS!");
	}
	std::memcpy(&map_pal[128][0],data,size);
	// load SYSTEM.PAL palette chunk for maps
	if(common_fs->GetFile("SYSTEM.PAL",&data,&size) || size != 32*3)
	{
		Release();
		if(status_list)
			status_list(" - missing SYSTEM.PAL!");
		throw runtime_error("SYSTEM.PAL not found in COMMON.FS!");
	}
	std::memcpy(&map_pal[224][0],data,size);

	// Strategic interface palette is assembled from the same three banks as
	// the original DOS screens:
	//   0..127   = _SHARED1.PAL (common strategic chrome)
	//   128..191 = STRATEGY.PAL (page/general bank)
	//   192..255 = BIG_MAP.PAL (stone/buttons and VM_* toolbar glyphs)
	//
	// The last bank matters for VM_*.ICO specifically: their foreground uses
	// palette index 196 and their encoded black shadow is remapped to 254.
	// In BIG_MAP.PAL those are light grey/white and black respectively. Leaving
	// STRATEGY.PAL in this bank makes the same original icons render blue/grey.
	if(common_fs->GetFile("STRATEGY.PAL", &data, &size) || size != 256*3)
	{
		// Older/incomplete data sets may not contain it. Preserve functionality,
		// but use the deterministic map palette instead of uninitialised colours.
		std::memcpy(strategy_pal, map_pal, sizeof(strategy_pal));
		if(status_list)
			status_list(" - STRATEGY.PAL missing; strategic graphics use map palette fallback.");
	}
	else
	{
		std::memcpy(strategy_pal, data, sizeof(strategy_pal));
	}
	if(!common_fs->GetFile("_SHARED1.PAL", &data, &size) && size == 128*3)
		std::memcpy(&strategy_pal[0][0], data, size);
	if(!common_fs->GetFile("BIG_MAP.PAL", &data, &size) && size == 64*3)
		std::memcpy(&strategy_pal[192][0], data, size);
	// load CURSOR.PAL palette chunk for maps - ###todo: not sure where to place this
	/*if(common_fs->GetFile("CURSOR.PAL",&data,&size) || size != 6*3)
	{
		Release();
		if(status_list)
			status_list(" - missing CURSOR.PAL!");
		throw runtime_error("CURSOR.PAL not found in COMMON.FS!");
	}
	std::memcpy(&map_pal[218][0],data,size);*/
	
	// load generic graphic resources
	if(status_list)
		status_list("Loading common graphics resources...");
	if(LoadAuxGraphics(common_fs,status_item))
	{
		Release();
		if(status_list)
			status_list(" - failed!");
		throw runtime_error("Loading common graphics resources failed!");
	}
	
	// load terrains
	if(status_list)
		status_list("Loading terrain graphics data...");
	vector<std::pair<string, std::wstring>> terrain_list = {
		{"T11.FS", files.terrain_t11_fs},
		{"PUST.FS", files.terrain_pust_fs},
		{"DEVAST.FS", files.terrain_devast_fs}
	};
	size_t terrainDone = 0;
	if (status_progress) status_progress(0, terrain_list.size());
	for(auto & terrain_src : terrain_list)
	{
		auto & name = terrain_src.first;
		// load terrain
		if(status_list)
			status_list(string_format(" - loading terrain \"%s\"",name.c_str()));

		// load FS
		wstring path = terrain_src.second;
		try{
			terrain_fs = new FSarchive(path);
		}catch(const runtime_error& error) {
			Release();
			if(status_list)
				status_list("   - failed!");
			throw runtime_error(string_format("Loading \"%ls\" archive failed (%s)!",path,error.what()));
		}

		// try load aux FS data
		wstring aux_path = std::filesystem::path(spec_path) / std::filesystem::path(name);
		try{			
			terrain_fs->Append(aux_path);
		}catch(...){
			// do nothing, optional data
		};
		
		// export terrain FS to temp folder (append-only)
		if(status_list)
			status_list("   - caching terrain data to temp...");
		if(terrain_fs->DumpToFolder(temp_root, true, true, true))
		{
			Release();
			if(status_list)
				status_list("   - export failed!");
			throw runtime_error(string_format("Caching terrain archive ''%s'' failed!",name.c_str()));
		}

		// make new terrain
		Terrain* new_terrain = new Terrain();
		if(new_terrain->Load(terrain_fs, map_pal, &gres, L2_classes, status_item))
		{
			Release();
			if(status_list)
				status_list(" - failed!");
			throw runtime_error(string_format("Loading terrain \"%s\" failed!",name.c_str()));
		}

		// loose FS data
		delete terrain_fs;
		terrain_fs = NULL;

		// store to list
		terrain.push_back(new_terrain);
		if (status_progress) status_progress(++terrainDone, terrain_list.size());
	}

		
	// load FSU data
	if(status_list)
		status_list("Loading units graphics data (UNITS.FSU)...");
	wstring fsu_path = files.units_fsu;
	try{
		units_fsu = new FSUarchive(fsu_path, status_item, status_progress);
	}catch(const runtime_error& error) {
		Release();
		if(status_list)
			status_list(" - failed!");
		throw runtime_error(string_format("Loading UNITS.FSU units graphics failed (%s)!",error.what()));
	}	


	// load JEDNOTKY.DEF units definition file
	if(status_list)
		status_list("Loading units definitions (JEDNOTKY.DEF)...");
	if(common_fs->GetFile("JEDNOTKY.DEF", &data, &size))
	{		
		Release();
		if(status_list)
			status_list(" - loading failed!");
		throw runtime_error("JEDNOTKY.DEF not found in COMMON.FS!");
	}
	try{
		units = new SpellUnits(data, size, units_fsu, &gres, sounds, unit_bonuses);
	}catch(const runtime_error& error) {
		Release();
		if(status_list)
			status_list(" - decoding failed!");
		throw runtime_error(string_format("Decoding JEDNOTKY.DEF failed (%s)!",error.what()));
	}

	// All fourteen original language tables belong to COMMON.FS and share
	// the retail edition selected by JEDNOTKY.DEF (not the OS locale).
	// Store the tables separately: an index in OTHER is not an index in
	// BIG_MAP, and neither is a unit ID unless the source specifies so.
	struct OriginalLanguageResource
	{
		const char* stem;
		size_t minimumEntries;
	};
	// Minimum verified from original CZ/EN retail archives. Some EN releases
	// have additional BUTTONS, OTHER, RESEARCH and SPECOBJ entries.
	static constexpr OriginalLanguageResource kOriginalLanguageResources[] = {
		{"BIG_MAP", 30}, {"BUTTONS", 72}, {"DISPLAY", 2},
		{"HODNOSTI", 18}, {"INFOTEXT", 35}, {"MESIACE", 12},
		{"MOSTY", 4}, {"MURY", 4}, {"OTHER", 59},
		{"RESEARCH", 140}, {"SELTAB", 5}, {"SPECOBJ", 11},
		{"UNITS", 87}, {"UPGRADES", 22}
	};
    text_language = SelectSpellLanguage(units->IsEnglish(),
        !common_fs->GetFile("UNITS.CZ").empty(),
        !common_fs->GetFile("UNITS.ENG").empty(),
        !common_fs->GetFile("UNITS.PL").empty(),
        !common_fs->GetFile("UNITS.IT").empty());
    const char* extension = SpellLanguageExtension(text_language);
    if (status_list)
        status_list(string_format(" - original language resources: %s", extension));
	for (const auto& resource : kOriginalLanguageResources)
	{
		const char* stem = resource.stem;
		const std::string filename = std::string(stem) + extension;
		if (common_fs->GetFile(filename.c_str(), &data, &size))
		{
			if (status_list)
				status_list(string_format("WARNING: %s missing in COMMON.FS.", filename.c_str()));
			continue;
		}
		auto lines = ParseOriginalLanguageLines(data, size);
		// These two original tables have strict fixed offsets relied upon by
		// the engine: 87 type IDs, nine (full name, abbreviation) rank pairs.
		if (lines.size() < resource.minimumEntries ||
			(std::string(stem) == "UNITS" && lines.size() != units->GetUnits().size()) ||
			(std::string(stem) == "HODNOSTI" && lines.size() != 18))
		{
			if (status_list)
				status_list(string_format("WARNING: Invalid original table %s (%zu entries).",
					filename.c_str(), lines.size()));
			continue;
		}
		if (status_list)
			status_list(string_format(" - original %s: %zu entries", filename.c_str(), lines.size()));
		original_language_tables.emplace(stem, std::move(lines));
	}

	// Destructible classes were initialized before the edition was known;
	// their older SpellStringTable fallback prefers CZ if both exist.
	// Reattach their display names from THIS edition's original language tables.
	// Keep class IDs, HP, defence and gameplay data completely unchanged.
	if (L2_classes)
	{
		const auto applyObjectNames = [&](const char* group,
			const std::vector<SpellL2classRec*>& objects)
		{
			for (auto* object : objects)
			{
				if (!object || object->index < 0) continue;
				const auto name = GetOriginalText(group, static_cast<size_t>(object->index));
				if (!name.empty())
					object->name = name;
			}
		};
		applyObjectNames("MURY", L2_classes->GetWallList());
		applyObjectNames("MOSTY", L2_classes->GetBridgeList());
		applyObjectNames("SPECOBJ", L2_classes->GetSpecList());
	}

	// JEDNOTKY.DEF contains the binary unit definitions, but its name fields
	// are English even in an untouched Czech retail installation. The game's
	// original UNITS.CZ/UNITS.ENG are the authoritative displayed names.
	const auto nameTable = original_language_tables.find("UNITS");
	if (nameTable == original_language_tables.end() ||
		!ApplyOriginalUnitNames(units, nameTable->second))
	{
		if (status_list)
			status_list("WARNING: UNITS language table unavailable; using raw JEDNOTKY.DEF names.");
	}

	// load font file
	if(status_list)
		status_list("Loading font files...");
	const char* fontResource = SpellMainFontResource(text_language);
    if (status_list)
        status_list(string_format(" - main font resource: %s", fontResource));
	if(common_fs->GetFile(fontResource,&data,&size))
	{
		// failed
		Release();
		if(status_list)
			status_list(" - loading main spellcross font file failed!");
		throw runtime_error(string_format("Font file %s not found in COMMON.FS!", fontResource));
	}
	try{
		font = new SpellFont(data, size);
	}catch(const runtime_error& error) {
		Release();
		if(status_list)
			status_list(" - failed!");
		throw runtime_error(string_format("Decoding font file failed (%s)!",error.what()));
	}

	// close common.fs
	delete common_fs;
	common_fs = NULL;


	// load TEXTS.FS
	if(status_list)
		status_list("Loading string tables...");
	wstring texts_path = files.texts_fs;
	FSarchive* texts_fs = new FSarchive(texts_path);
	try{
		texts = new SpellTexts(texts_fs, text_language, sounds);
	}catch(const runtime_error& error) {
		delete texts_fs;
		Release();
		if(status_list)
			status_list(" - failed!");
		throw runtime_error(string_format("Decoding string tables failed (%s)!",error.what()));
	}
	delete texts_fs;

	
	// load INFO.FS (units art)
	if(status_list)
		status_list("Loading units info/renders (INFO.FS)...");
	wstring info_path = files.info_fs;
	try{
		info = new FSarchive(info_path);
	}catch(const runtime_error& error) {
		Release();
		if(status_list)
			status_list(" - failed!");
		throw runtime_error(string_format("Decoding INFO.FS failed (%s)!",error.what()));
	}
	

	// load special tiles
	if(status_list)
		status_list("Loading special tiles (selection, etc.)...");
	if(GenerateSpecialTiles())
	{
		Release();
		if(status_list)
			status_list(" - failed!");
		throw runtime_error("Loading special selection tiles failed!");
	}

	// load aux 7pix font (optional)
	if (status_list) status_list("Loading aux 7-pix font...");
	std::filesystem::path font7_path = std::filesystem::path(spec_path) / "font_spellcross_7pix.fnt";

	try {
		font7 = new SpellFont(font7_path.wstring());
		if (status_list) status_list(" - OK");
	}
	catch (const std::exception&) {
		font7 = nullptr; // fallback: no 7pix font
		if (status_list) status_list(" - failed! (optional, continuing)");
		// NEHÁZET, jen log
	}

	// load aux 14pix font and merge it to spellcross font (optional)
	if (status_list) status_list("Loading aux 14-pix font...");
	std::filesystem::path font14_path = std::filesystem::path(spec_path) / "font_spellcross_14pix.fnt";

	try {
		SpellFont font14_aux(font14_path.wstring());
		if (font) font->Merge(font14_aux);
		if (status_list) status_list(" - OK");
	}
	catch (const std::exception&) {
		if (status_list) status_list(" - failed! (optional, continuing)");
		// NEHÁZET
	}

	// copy fonts to terrains (guard font7)
	for (auto& terr : terrain) {
		terr->font = font;
		terr->font7 = font7; // may be nullptr, code using it must handle that
	}

	// load video resources
	if(status_list)
		status_list("Loading video resources (MOVIE.FS, SPEAKER.FS)...");		
	try {
		auto vid_paths ={cd_data_path,data_path};
		videos = new SpellVideoResources(vid_paths);
	}
	catch(const runtime_error& error) {
		Release();
		if(status_list)
			status_list(" - failed!");
		throw runtime_error(string_format("Loading video resources from MOVIE.FS and SPEAKER.FS failed (%s)!",error.what()));
	}
	
}

// Native core bootstrapping. This path never opens retail FS/FSU files.
SpellData::SpellData(const std::wstring& pak_directory,const std::wstring& spec_path,
    std::function<void(std::string)> status_list,std::function<void(std::string)> status_item,
    std::function<void(size_t,size_t)> status_progress)
    : native_provider(std::make_unique<sc::native_pak::Provider>(std::filesystem::path(pak_directory)))
{
    using namespace sc::native_pak;
    auto& p=*native_provider;
    p.require_game_dataset();
    text_language=p.edition()=="en"?SpellLang::ENG:SpellLang::CZE;
    data_path=spell_data_root=pak_directory;cd_data_path.clear();
    std::memset(map_pal,0,sizeof(map_pal));std::memset(strategy_pal,0,sizeof(strategy_pal));
    Assets assets(p);
    auto step=[&](const char* name){
        if(!status_list)return;
        std::string message(name);
        if(message.rfind("Loading ",0)==0)message+="...";
        status_list(message);
    };
    auto common=[&](const std::string& name)->const Resource&{return assets.resolve("COMMON.FS",name);};
    auto palette=[&](const char* name,uint8_t* dest,std::size_t count){
        auto bytes=p.payload(common(name).id,count);
        if(bytes.size()!=count)fail(std::string("Native palette size mismatch: ")+name);
        std::memcpy(dest,bytes.data(),count);
    };
    try{
        step("Loading native palette banks");
        palette("UNITS.PAL",&map_pal[128][0],96*3);palette("SYSTEM.PAL",&map_pal[224][0],32*3);
        palette("STRATEGY.PAL",&strategy_pal[0][0],256*3);
        palette("_SHARED1.PAL",&strategy_pal[0][0],128*3);
        palette("BIG_MAP.PAL",&strategy_pal[192][0],64*3);
        step("Loading native sound samples");
        sounds=new SpellSounds(p,16,status_item,status_progress);
        step("Loading native MIDI files");
        midi=new SpellMIDI(p,status_item,status_progress);
        // Read the converted music definition, never an original archive.
        std::string musicDefinition;
        try{
            const auto& music=common("MUSIC.DEF");
            if(music.payload.ends_with("/script.json")){
                for(const auto& record:decode_script(parse_bytes(p.payload(music.id))))
                    musicDefinition+=record.source+"\n";
            }else if(music.payload.ends_with("/text.txt")){
                musicDefinition=assets.text(music.id);
            }else{
                fail("Unsupported native MUSIC.DEF representation");
            }
        }catch(const std::exception& error){
            if(status_list)status_list(std::string(" - Native MUSIC.DEF unavailable: ")+error.what());
        }
        midi->ConfigureOriginalMusicDefinition(musicDefinition,FindOriginalMusicDirectory());
        step("Loading native object classes and bonuses");
        L2_classes=new SpellL2classes(p,sounds,SpellLanguageExtension(text_language));
        SpellDEF bonus_def(decode_script(parse_bytes(p.payload(common("BONUSES.DEF").id))));
        unit_bonuses=new UnitBonuses(bonus_def);
        step("Loading native tactical graphics");
        if(LoadNativeAuxGraphics(p,status_item))fail("Native auxiliary graphics failed");
        step("Loading native terrain");
        size_t terrainDone=0;
        if(status_progress)status_progress(0,3);
        for(const auto* archive:{"T11.FS","PUST.FS","DEVAST.FS"}){
            auto t=std::make_unique<Terrain>();
            if(t->LoadNative(p,archive,map_pal,&gres,L2_classes,status_item))fail("Native terrain failed");
            terrain.push_back(t.get());t.release();
            if(status_progress)status_progress(++terrainDone,3);
        }
        step("Loading native unit sprites");
        std::optional<J> context;
        if(auto r=p.optional_leaf("UNITS.FSA"))
            context=assets.document(r->id,"spellcross-fsu-context");
        units_fsu=new FSUarchive(p,context?&*context:nullptr,status_item,status_progress);
        if(!context){
            // Project-supplied auxiliary coordinates, not retail game data.
            auto path=(std::filesystem::path(spec_path)/"units.fsa").wstring();
            if(units_fsu->LoadAuxData(path))fail("Native unit fire origins require project units.fsa or PAK context");
        }
        step("Loading native unit definitions");
        units=new SpellUnits(assets.document(common("JEDNOTKY.DEF").id,"spellcross-units"),units_fsu,&gres,sounds,unit_bonuses);
        if(units->IsEnglish()!=(text_language==SpellLang::ENG))fail("Native edition and unit layout mismatch");
        step("Loading native language tables");
        for(const auto* stem:{"BIG_MAP","BUTTONS","DISPLAY","HODNOSTI","INFOTEXT","MESIACE","MOSTY","MURY","OTHER","RESEARCH","SELTAB","SPECOBJ","UNITS","UPGRADES"}){
            auto name=std::string(stem)+SpellLanguageExtension(text_language);
            auto table=assets.language(common(name).id);
            std::vector<std::string> lines;
            for(const auto& text:table.entries){
                auto wide=wxString::FromUTF8(text.data(),text.size());
                if(!text.empty()&&wide.empty())fail("Invalid native language table UTF-8");
                lines.push_back(wstring2stringCP895(wide.ToStdWstring()));
            }
            original_language_tables.emplace(stem,std::move(lines));
        }
        if(!ApplyOriginalUnitNames(units,original_language_tables.at("UNITS")))fail("Native unit names do not match definitions");
        if(original_language_tables.at("HODNOSTI").size()!=18)fail("Invalid native rank table");
        step("Loading native font and mission text");
        font=make_engine_font(assets,common(SpellMainFontResource(text_language)).id).release();
        // These two fonts are supplemental project-authored data, not retail
        // archives. Retain the same optional glyph extensions as the legacy UI.
        try{font7=new SpellFont((std::filesystem::path(spec_path)/"font_spellcross_7pix.fnt").wstring());}
        catch(const std::exception&){font7=nullptr;}
        try{SpellFont extra((std::filesystem::path(spec_path)/"font_spellcross_14pix.fnt").wstring());font->Merge(extra);}
        catch(const std::exception&){}
        texts=new SpellTexts(p,text_language,sounds);
        for(auto* t:terrain){t->font=font;t->font7=font7;}
        if(GenerateSpecialTiles())fail("Native special tiles failed");
        // Index native movies; actual MKV playback and INFO consumers still
        // require migration before exposing the gameplay startup mode.
        videos=new SpellVideoResources(p);
        step("Native core resources initialized");
    }catch(...){Release();throw;}
}

std::wstring SpellData::NativeCampaignPath(const std::string& filename) const
{
    if(!native_provider)return {};
    try{
        const auto& r=native_provider->scoped_resource("COMMON.FS",std::filesystem::path(filename).filename().string());
        if(r.status!="converted"||(!r.payload.ends_with("/script.json")&&!r.payload.ends_with("/map.json")))return {};
        // Logical identifier, not a file on disk.
        return std::filesystem::path(sc::native_pak::leaf(r.name)).wstring();
    }catch(const std::exception&){return {};}
}
bool SpellData::LoadCampaignLevel(const std::string& path,LevelData& out,std::string* error) const
{
    if(!native_provider){LevelLoader loader;return loader.LoadLevelDef(path,out,error);}
    try{
        const auto& r=native_provider->scoped_resource("COMMON.FS",std::filesystem::path(path).filename().string());
        return sc::native_pak::load_level(*native_provider,r.id,out,[](const std::string& s){
            return wstring2stringCP895(wxString::FromUTF8(s.data(),s.size()).ToStdWstring());
        });
    }catch(const std::exception& e){if(error)*error=e.what();return false;}
}
bool SpellData::ReadNativeText(const std::string& archive,const std::string& name,std::wstring& out) const
{
    out.clear();if(!native_provider)return false;
    try{
        sc::native_pak::Assets assets(*native_provider);
        const auto& r=assets.resolve(archive,name);
        auto s=assets.text(r.id);
        auto w=wxString::FromUTF8(s.data(),s.size());
        if(!s.empty()&&w.empty())return false;
        out=w.ToStdWstring();return true;
    }catch(const std::exception&){return false;}
}
bool SpellData::ReadNativeFrame(const std::string& archive,const std::string& name,
    StrategicOriginalRenderer::IndexedAsset& out) const
{
    out={};if(!native_provider)return false;
    const auto cache_key=sc::native_pak::key(archive)+"::"+sc::native_pak::key(name);
    bool ok=false;
    if(native_ui_frames.find(cache_key,out,ok))return ok;
    try{
        const auto& r=native_provider->scoped_resource(archive,name);
        auto f=sc::native_pak::decode_frame(native_provider->resource_frame(r.id));
        out.width=f.width;out.height=f.height;out.x=f.origin_x;out.y=f.origin_y;
        out.indices=std::move(f.indices);out.opacity=std::move(f.opacity);
        out.rgb=std::move(f.rgb);out.known=std::move(f.known);
        if(f.opaque_zero_display_index)out.opaque_zero_display_index=static_cast<int>(*f.opaque_zero_display_index);
        native_ui_frames.put(cache_key,out,true,out.indices.size()+out.opacity.size()+out.rgb.size()+out.known.size());
        return true;
    }catch(const std::exception&){
        out={};native_ui_frames.put(cache_key,out,false,0);return false;
    }
}
bool SpellData::ReadNativeAdjacency(const std::string& name,std::vector<uint32_t>& out) const
{
    out.clear();if(!native_provider)return false;
    try{
        using namespace sc::native_pak;
        auto& r=native_provider->scoped_resource("COMMON.FS",name);
        auto j=parse_bytes(native_provider->payload(r.id));schema(j,"spellcross-retail-table");
        if(j.at("kind").str()!="territory-adjacency"||j.at("masks").arr().size()!=32)return false;
        for(const auto& mask:j.at("masks").arr()){
            auto n=mask.num();if(n>0xffffffffu){out.clear();return false;}
            out.push_back(static_cast<uint32_t>(n));
        }
        return true;
    }catch(const std::exception&){out.clear();return false;}
}

bool SpellData::ReadNativeMask(const std::string& name,int& width,int& height,std::vector<uint8_t>& out) const
{
    width=height=0;out.clear();
    if(!native_provider)return false;
    try{
        auto& r=native_provider->scoped_resource("COMMON.FS",name);
        if(r.format!="CLK")return false;
        StrategicOriginalRenderer::IndexedAsset f;
        if(!ReadNativeFrame("COMMON.FS",name,f))return false;
        width=f.width;height=f.height;out=std::move(f.indices);return true;
    }catch(const std::exception&){return false;}
}

bool SpellData::ReadNativeIndexed(const std::string& archive,const std::string& name,std::vector<uint8_t>& out) const
{
    out.clear();
    if(!native_provider)return false;
    try{
        using namespace sc::native_pak;
        Assets assets(*native_provider);const auto& r=assets.resolve(archive,name);
        if(r.payload.ends_with("/palette.rgb")||r.payload.ends_with("/filter.u8")){
            bool ok=false;
            if(native_ui_palettes.find(r.id,out,ok))return ok;
            out=native_provider->payload(r.id);
            native_ui_palettes.put(r.id,out,true,out.size());return true;
        }
        if(r.frame_count!=1||r.format=="CLK")return false;
        StrategicOriginalRenderer::IndexedAsset f;
        if(!ReadNativeFrame(archive,name,f))return false;
        out=std::move(f.indices);return true;
    }catch(const std::exception&){return false;}
}

// cleanup spellcross data
SpellData::~SpellData(){Release();}
void SpellData::Release()
{
	// destroy terrain data
	for(auto & terr : terrain)
		delete terr;
	terrain.clear();	
	// clear units list
	if(units)
		delete units;
	units = NULL;
	// delete FSU unit data
	if(units_fsu)
		delete units_fsu;
	units_fsu = NULL;
	// delete font
	if(font)
		delete font;
	font = NULL;
	if(font7)
		delete font7;
	font7 = NULL;
	if(info)
		delete info;
	info = NULL;
	// Object class sounds reference the shared channel pool.
    if(L2_classes)delete L2_classes;
    L2_classes=nullptr;
	if(sounds)
		delete sounds;
	sounds = NULL;
	if(midi)
		delete midi;
	midi = NULL;
	if(texts)
		delete texts;
	texts = NULL;
	if(L2_classes)
		delete L2_classes;
	L2_classes = NULL;
	if(unit_bonuses)
		delete unit_bonuses;
	unit_bonuses = NULL;
	if(common_fs)
		delete common_fs;
	common_fs = NULL;
	if(terrain_fs)
		delete terrain_fs;
	terrain_fs = NULL;
	if(videos)
		delete videos;
	videos = NULL;
}

// auto build sprite context from all available spellcross maps
int SpellData::BuildSpriteContextOfMaps(wstring folder, string terrain_name,std::function<void(std::string)> status_cb)
{
	// for each file in given folder:
	int count = 0;
	for(const auto& entry : std::filesystem::directory_iterator(folder))
	{		
		if(wildcmp("*.DTA",wstring2string(entry.path().filename()).c_str()))
		{
			// this seems to be a map data file
			wstring map_path = entry.path();
			
			// try to load map
			SpellMap map;				
			if(map.Load(map_path, this))
				continue;

			// check if this is correct terrain type
			if(terrain_name.compare(map.terrain_name))
			{
				map.Close();
				continue;
			}

			string name = wstring2string(entry.path().filename());
			string status = string_format("Processing map #%d: %s",++count, name.c_str());
			if(status_cb)
				status_cb(status);

			// build context from entire map
			map.SelectTiles(SpellMap::SELECT_ADD);
			map.BuildSpriteContext();
			map.Close();
		}
	}


	string status = string_format("Done (%d files processed)",count);
	if(status_cb)
		status_cb(status);

	return(0);
}

// auto build house objects (DMAx_xxx tiles) from all available spellcross maps
int SpellData::BuildHouseObjectsOfMaps(wstring folder,string terrain_name,std::function<void(std::string)> status_cb)
{
	// for each file in given folder:
	int count = 0;
	for(const auto& entry : std::filesystem::directory_iterator(folder))
	{
		if(wildcmp("*.DTA",wstring2string(entry.path().filename()).c_str()))
		{
			// this seems to be a map data file
			wstring map_path = entry.path();

			// try to load map
			SpellMap map;
			if(map.Load(map_path,this))
				continue;

			// check if this is correct terrain type
			if(terrain_name.compare(map.terrain_name))
			{
				map.Close();
				continue;
			}

			string name = wstring2string(entry.path().filename());
			string status = string_format("Processing map #%d: %s",++count,name.c_str());
			if(status_cb)
				status_cb(status);

			// build context from entire map			
			map.BuildHouseObjects();
			map.Close();			
		}
	}


	string status = string_format("Done (%d files processed)",count);
	if(status_cb)
		status_cb(status);

	return(0);
}



// load generic graphics resources
int SpellData::LoadAuxGraphics(FSarchive *fs,std::function<void(std::string)> status_item)
{
	// init LZW decoder
	LZWexpand lzw(1000000);

	// for each file:
	for(auto & file : fs->GetFiles())
	{
		// get file data
		const char *name = file->name.c_str();
		int flen = file->data.size();
		uint8_t *data = file->data.data();
		uint8_t* data_end = &data[flen];

		if(wildcmp("I_*.LZ", name))
		{
			// units icons, fized width 60
			gres.AddRaw(data, flen, 60,flen/60, name, map_pal);
		}
		else if(strcmp(name, "LISTA_0.LZ") == 0 || strcmp(name,"LISTA_1.LZ") == 0)
		{
			// war map bottom panel
			gres.AddRaw(data,flen,640,flen/640,name,map_pal);
		}
		else if(strcmp(name,"LISTA_0B.LZ0") == 0)
		{
			// war map right panel overlay
			gres.AddRaw(data,flen,160,flen/160,name,map_pal);
		}
		else if(strcmp(name,"LISTAPAT.LZ") == 0)
		{
			// war map bottom panel side filling
			gres.AddRaw(data,flen,32,flen/32,name,map_pal);
		}
		else if(strcmp(name,"GU_LISTA.LZ") == 0)
		{
			// war map unit selection sub-panel
			gres.AddRaw(data,flen,145,flen/145,name,map_pal);
		}
		else if(strcmp(name,"LEV_GFK.LZ") == 0)
		{
			// experience mark
			gres.AddRaw(data,flen,9,flen/9,name,map_pal);
		}
		else if(strcmp(name,"M_ACCOMP.LZ") == 0 || strcmp(name,"M_FAILED.LZ") == 0)
		{
			// war map end title
			gres.AddRaw(data,flen,340,flen/340,name,map_pal);
		}
		else if(strcmp(name,"WM_STAT.LZ") == 0)
		{
			// Original 408x175 mission-result statistics panel.
			gres.AddRaw(data,flen,408,flen/408,name,map_pal);
		}
		else if(strcmp(name,"OPT_BAR.LZ") == 0)
		{
			// window frame
			gres.AddRaw(data,flen,10,flen/10,name,map_pal);
		}
		else if(strcmp(name,"MAP_OPT.LZ") == 0)
		{
			// window frame
			gres.AddRaw(data,flen,436,flen/436,name,map_pal);
		}
		else if(wildcmp("*.ICO",name) || wildcmp("*.BTN",name))
		{
			// ICO files (compression like in PNM files)			
			const bool strategic_resource =
				wildcmp("VM*.ICO", name) || wildcmp("VM*.BTN", name) ||
				strcmp(name, "LASTTERT.ICO") == 0;
			gres.AddICO(data, flen, name, strategic_resource ? strategy_pal : map_pal);
		}
		else if(wildcmp("*.CUR",name))
		{
			// CUR files (simple bitmaps with dimensions and transparencies)
			gres.AddCUR(data,flen,name,map_pal);
		}
		else if(wildcmp("*.GFK",name))
		{
			// GFK projection files: fixed 21x21 pixel with transparencies
			gres.AddRaw(data,flen,21,21,name,map_pal,true);
		}
		else if(strcmp(name,"I_ATTACK") == 0 || strcmp(name,"I_LOWER") == 0 || strcmp(name,"I_MOVE") == 0 || strcmp(name,"I_UPPER") == 0 || strcmp(name,"I_SELECT") == 0)
		{
			// raw icon files
			gres.AddRaw(data,flen,20,20,name,map_pal,false,true);
		}
		else if(strcmp(name,"I_TAB") == 0)
		{
			// raw icon files
			gres.AddRaw(data,flen,60,45,name,map_pal,false,true);
		}
		else if(wildcmp("RAM?HORZ.DTA",name))
		{
			// frame part
			gres.AddRaw(data,flen,76,flen/76,name,map_pal,true);
		}
		else if(wildcmp("RAM*.DTA",name))
		{
			// frame part
			gres.AddRaw(data,flen,10,flen/10,name,map_pal,true);
		}
		else if(wildcmp("*.PNM",name))
		{
			// PNM animations:
			gres.AddPNM(data,flen,name);
		}
		else
			continue;

		if(status_item)
			status_item(name);
	}

    return FinishAuxGraphics();
}

// Common tactical HUD / projectiles / cursor bootstrap for the native path.
// Exactly the same resource set and palette choices as LoadAuxGraphics.
int SpellData::LoadNativeAuxGraphics(sc::native_pak::Provider& provider,std::function<void(std::string)> status_item)
{
    using namespace sc::native_pak;
    struct Selection{const Resource* r;bool with_ext,fix_black,strategic;};
    std::map<std::string,Selection> selected;
    std::set<std::string> seen;
    for(auto* r:provider.archive_resources("COMMON.FS")){
        auto name=leaf(r->name);
        const char* n=name.c_str();
        bool ext=wildcmp("*.GFK",n)||wildcmp("RAM*.DTA",n)||wildcmp("*.CUR",n);
        bool black=name=="I_ATTACK"||name=="I_LOWER"||name=="I_MOVE"||name=="I_UPPER"||name=="I_SELECT"||name=="I_TAB";
        bool strategic=wildcmp("VM*.ICO",n)||wildcmp("VM*.BTN",n)||name=="LASTTERT.ICO";
        bool raw=wildcmp("I_*.LZ",n)||name=="LISTA_0.LZ"||name=="LISTA_1.LZ"||name=="LISTA_0B.LZ0"||
            name=="LISTAPAT.LZ"||name=="GU_LISTA.LZ"||name=="LEV_GFK.LZ"||name=="M_ACCOMP.LZ"||
            name=="M_FAILED.LZ"||name=="WM_STAT.LZ"||name=="OPT_BAR.LZ"||name=="MAP_OPT.LZ";
        if(!ext&&!black&&!raw&&!wildcmp("*.ICO",n)&&!wildcmp("*.BTN",n)&&!wildcmp("*.PNM",n))continue;
        if(!seen.insert(name).second||r->status!="converted"||r->atlas_entry.empty()||!r->frame_count)
            fail("Missing/duplicate native common graphic: "+name);
        selected.emplace(r->id,Selection{r,ext,black,strategic});
    }
    std::map<std::string,std::vector<IndexedFrame>> animations;
    std::set<std::string> loaded;
    for(const auto& group:provider.groups()){
        if(std::none_of(selected.begin(),selected.end(),[&](const auto& pair){
            const auto* r=pair.second.r;return r->package==group.package&&r->atlas_entry==group.entry;
        }))continue;
        visit_indexed_if(provider,group.name,[&](const Resource& r){return selected.contains(r.id);},
            [&](const J& meta,IndexedFrame frame){
                auto id=meta.at("id").str();const auto& s=selected.at(id);auto name=leaf(s.r->name);
                auto ordinal=meta.at("frame").num();
                if(s.r->format=="PNM"){
                    auto& frames=animations[id];
                    if(ordinal!=frames.size())fail("Native PNM frame order mismatch");
                    frames.push_back(std::move(frame));
                }else{
                    if(ordinal||!loaded.insert(id).second)fail("Unexpected native UI frame");
                    gres.AddNativeFrame(frame,name.c_str(),s.strategic?strategy_pal:map_pal,s.with_ext,s.fix_black);
                    if(status_item)status_item(name);
                }
            });
    }
    for(const auto& [id,frames]:animations){
        const auto& r=*selected.at(id).r;
        if(frames.size()!=r.frame_count||!loaded.insert(id).second)fail("Incomplete native PNM");
        auto name=leaf(r.name);gres.AddNativePNM(frames,name.c_str());
        if(status_item)status_item(name);
    }
    if(loaded.size()!=selected.size())fail("Incomplete common graphic load");
    return FinishAuxGraphics();
}

int SpellData::FinishAuxGraphics()
{
	// make round LED indicators for mission HUD
	gres.AddLED(204,"RLED_OFF",map_pal);
	gres.AddLED(253,"RLED_ON",map_pal);
	gres.AddLED(229,"YLED_ON",map_pal);
	
	// --- DO NOT ADD ANYTHING TO LIST AFTER HERE!!! it would change memory locations!

	// make direct (fast) links to some resoruces
	gres.red_led_off = gres.GetResource("RLED_OFF");
	gres.red_led_on = gres.GetResource("RLED_ON");
	gres.yellow_led_on = gres.GetResource("YLED_ON");
	gres.wm_hud = gres.GetResource("LISTA_0");
	gres.wm_hud_enemy = gres.GetResource("LISTA_1");
	gres.wm_hud_sides = gres.GetResource("LISTAPAT");
	gres.wm_hud_overlay = gres.GetResource("LISTA_0B");
	gres.wm_form[0] = gres.GetResource("WM_FORM0");
	gres.wm_form[1] = gres.GetResource("WM_FORM1");
	gres.wm_form[2] = gres.GetResource("WM_FORM2");
	gres.wm_exp_mark = gres.GetResource("LEV_GFK");
	gres.wm_freeze = gres.GetResource("MRAZIK");
	gres.wm_paralyze = gres.GetResource("PARALIZ");
	gres.wm_btn_idle = gres.GetResource("MAINB__D");
	gres.wm_btn_hover = gres.GetResource("MAINB__A");
	gres.wm_btn_press = gres.GetResource("MAINB__P");
	gres.wm_glyph_air = gres.GetResource("AIRUNIT");
	gres.wm_glyph_center_unit = gres.GetResource("CENTRUNIT");
	gres.wm_glyph_down = gres.GetResource("DOWN");
	gres.wm_glyph_up = gres.GetResource("UP");
	gres.wm_glyph_radar_down = gres.GetResource("RADAROFF");
	gres.wm_glyph_radar_up = gres.GetResource("RADARON");
	gres.wm_glyph_end_turn = gres.GetResource("ENDTURN");
	gres.wm_glyph_goto_unit = gres.GetResource("GOTOUNIT");
	gres.wm_glyph_ground = gres.GetResource("GRNDUNIT");
	gres.wm_glyph_map = gres.GetResource("MAP");
	gres.wm_glyph_heal = gres.GetResource("HEAL");
	gres.wm_glyph_unit_info = gres.GetResource("INFO");
	gres.wm_glyph_next = gres.GetResource("NEXT");
	gres.wm_glyph_options = gres.GetResource("OPTIONS");
	gres.wm_glyph_next_unused = gres.GetResource("PREVIOUS");
	gres.wm_glyph_retreat = gres.GetResource("RETREAT");
	gres.wm_glyph_end_placement = gres.GetResource("UKONCEN");
	gres.wm_glyph_info = gres.GetResource("UNITINFO");
	gres.wm_glyph_place_unit = gres.GetResource("UKONCEN");
	gres.wm_sel_tab = gres.GetResource("I_TAB");
	gres.wm_sel_attack = gres.GetResource("I_ATTACK");
	gres.wm_sel_move = gres.GetResource("I_MOVE");
	gres.wm_sel_upper = gres.GetResource("I_UPPER");
	gres.wm_sel_lower = gres.GetResource("I_LOWER");
	gres.wm_sel_select = gres.GetResource("I_SELECT");
	gres.wm_frame_horz = gres.GetResource("RAM2HORZ.DTA");
	gres.wm_frame_vert = gres.GetResource("RAM2VERT.DTA");
	gres.wm_frame_corner = gres.GetResource("RAM2ROH.DTA");
	gres.wm_map_opt_frame = gres.GetResource("MAP_OPT");
	gres.wm_map_opt_btn_disabled = gres.GetResource("WMOPT__D");
	gres.wm_map_opt_btn_idle = gres.GetResource("WMOPT__N");
	gres.wm_map_opt_btn_hover = gres.GetResource("WMOPT__A");
	gres.wm_map_opt_btn_down = gres.GetResource("WMOPT__P");
	gres.wm_map_units_list = gres.GetResource("GU_LISTA");

	// render cursors
	gres.cur_pointer = gres.RenderCUR("SIPKA.CUR");
	gres.cur_wait = gres.RenderCUR("WAIT.CUR");
	gres.cur_select = gres.RenderCUR("SELECT.CUR");
	gres.cur_question = gres.RenderCUR("OTAZNIK.CUR");
	gres.cur_move = gres.RenderCUR("DOJAZD.CUR");
	gres.cur_attack_down = gres.RenderCUR("TARGT_D.CUR");
	gres.cur_attack_up = gres.RenderCUR("TARGT_U.CUR");
	gres.cur_attack_up_down = gres.RenderCUR("TARGT_UD.CUR");
	gres.cur_info = gres.RenderCUR("UNT_INF.CUR");

	// The printed retail manual also shows a plain crosshair. The English
	// COMMON.FS has only the three layer-specific target cursors. Reconstruct
	// the plain crosshair from their common original pixels: take the upper
	// portion without the up-arrow from TARGT_D and the clean lower tip from
	// TARGT_U. Do not bundle copyrighted assets or mutate the source sprites.
	auto* down = gres.GetResource("TARGT_D.CUR");
	auto* up = gres.GetResource("TARGT_U.CUR");
	if (down && up && down->x_size == 20 && down->y_size == 24 &&
		up->x_size == 20 && up->y_size == 21 &&
		down->pixels.size() == 480 && up->pixels.size() == 420)
	{
		SpellGraphicItem generic = *down;
		generic.y_size = 21;
		generic.pixels.resize(420);
		std::copy(up->pixels.begin() + 18 * 20, up->pixels.end(),
			generic.pixels.begin() + 18 * 20);
		gres.cur_attack = generic.RenderCUR(true);
	}
	else
		gres.cur_attack = gres.RenderCUR("TARGT_D.CUR");

	// unit cursor
	gres.pnm_sipka = gres.GetPNM("SIPKA");
	
	// order projectiles
	gres.SortProjectiles();

	return(0);
}


// generate special tiles (solid A-M, grid A-M, selection A-M), call only after at least one terrain loaded!
int SpellData::GenerateSpecialTiles()
{
	for(int slope = 'A'; slope <= 'M'; slope++)
	{
		// get any tile for the slope
		std::string wild = "PLx*";
		wild[2] = slope;
		Sprite *spr = terrain[0]->GetSpriteWild(wild.c_str(),Terrain::WildMode::FIRST);
		if(!spr)
			return(1);
		special.select[slope - 'A'] = *spr;
		special.solid[slope - 'A'] = special.select[slope - 'A'];
		Sprite *sel = &special.select[slope - 'A'];
		Sprite* solid = &special.solid[slope - 'A'];
		
		// clear selection sprite
		uint8_t* data = sel->data.data();
		for(int y = 0; y < sel->y_size; y++)
		{
			int ofs = *(int*)data; data += sizeof(int);
			int len = *(int*)data; data += sizeof(int);
			std::memset(data, 0x00, len);
			data += len;
		}

		// clear solid sprite
		data = solid->data.data();
		for(int y = 0; y < solid->y_size; y++)
		{
			int ofs = *(int*)data; data += sizeof(int);
			int len = *(int*)data; data += sizeof(int);
			std::memset(data,0xFF,len);
			data += len;
		}
		
		// make selection frame
		const int fwidth = 3;
		const int fxgap = 3;
		const int fygap = 2;
		const uint8_t sel_color = 0xC1;
		/*for(int y = spr->y_ofs+fygap; y < spr->y_ofs + spr->y_size - fygap; y++)
		{
			int x_first = -1;
			int x_last = -1;
			for(int x = spr->x_ofs; x <= spr->x_ofs + spr->x_size; x++)
			{
				auto *pix = spr->GetPixel(x,y);
				if(pix && x_first < 0)
					x_first = x;
				if(pix)
					x_last = x;
			}
			if(x_last < 0 || x_first < 0)
				continue;
			for(int x = x_first + fxgap; x <= (std::min)(x_first + fxgap + fwidth,x_last - fxgap); x++)
				spr->SetPixel(x,y,sel_color);
			for(int x = x_last - fxgap; x >= (std::max)(x_last - fxgap - fwidth,x_first + fxgap); x--)
				spr->SetPixel(x,y,sel_color);
		}*/
		for(int x = sel->x_ofs+3; x < sel->x_ofs + sel->x_size - 3; x++)
		{
			int y_first = -1000;
			int y_last = -1000;
			for(int y = sel->y_ofs; y <= sel->y_ofs + sel->y_size; y++)
			{
				auto* pix = sel->GetPixel(x,y);
				if(pix && y_first <= -1000)
					y_first = y;
				if(y_first > -1000 && !pix)
				{
					y_last = y - 1;
					break;
				}
			}
			if(y_last <= -1000 || y_first <= -1000)
				continue;
			for(int y = y_first + fygap; y <= (std::min)(y_first + fygap + fwidth,y_last - fygap); y++)
				sel->SetPixel(x,y,sel_color);
			for(int y = y_last - fygap; y >= (std::max)(y_last - fygap - fwidth,y_first + fygap); y--)
				sel->SetPixel(x,y,sel_color);
		}

		// make grid edges
		const uint8_t grid_color = 0xC1;
		special.grid[slope - 'A'] = special.solid[slope - 'A'];
		Sprite* grid = &special.grid[slope - 'A'];
		for(int x = grid->x_ofs; x < grid->x_ofs + grid->x_size; x++)
		{
			int y_first = -1000;
			for(int y = sel->y_ofs; y <= sel->y_ofs + sel->y_size; y++)
			{
				auto* pix = sel->GetPixel(x,y);
				if(pix && y_first <= -1000)
				{
					y_first = y;
					grid->SetPixel(x,y,grid_color);
				}
				if(y_first > -1000 && !pix)
				{
					grid->SetPixel(x,y - 1,grid_color);
					break;
				}
			}
		}
		
	}

	return(0);
}

// get number of loaded terraings
int SpellData::GetTerrainCount()
{
	return(terrain.size());
}
// get terrain pointer by terrain name or return NULL
Terrain* SpellData::GetTerrain(const char* name)
{
	for(auto & terr : terrain)
		if(_stricmp(terr->name.c_str(), name) == 0)
			return(terr);
	return(NULL);
}
// get terrain pointer by index or NULL
Terrain* SpellData::GetTerrain(int index)
{
	if(index >= terrain.size())
		return(NULL);
	return(terrain[index]);
}



