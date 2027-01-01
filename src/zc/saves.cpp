#include "zc/saves.h"

#include "allegro/color.h"
#include "allegro/file.h"
#include <expected>
#include "base/general.h"
#include "zalleg/packfile.h"
#include "core/misctypes.h"
#include "core/dmap.h"
#include "core/qst.h"
#include "base/util.h"
#include "base/win_encoding.h"
#include "base/zapp.h"
#include "core/zdefs.h"
#include "zalleg/zsys.h"
#include "dialog/info.h"
#include "zc/zelda.h"
#include "zc/ffscript.h"
#include "zc/replay.h"
#include "pal.h"
#include "tiles.h"
#include "items.h"
#include "zalleg/zsyssimple.h"
#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <system_error>
#include <vector>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <fmt/format.h>

namespace fs = std::filesystem;

#ifdef __EMSCRIPTEN__
#include "base/emscripten_utils.h"
#endif

static const char *SAVE_HEADER = "ZQuest Classic Save File";
static const char *OLD_SAVE_HEADER = "Zelda Classic Save File";
static int currgame = -1;
static std::vector<save_t> saves;
static bool save_current_replay_games;

// Sizes in a save come from the file and are allocated before anything is read into them, so
// they need a limit. Scripts can grow an array well past the usual array size (reading a file
// or a websocket message into it), so this is only far more than any real save holds.
static const dword MAX_SAVED_ARRAY_SIZE = 1 << 24;

static bool initialize_new_save(save_t* save, std::string& err);

void save_t::unload()
{
	if (this->game)
		delete this->game;
	else
		delete this->header;
	this->game = nullptr;
	this->header = nullptr;
}
save_t::~save_t()
{
	unload();
}

static fs::path get_legacy_save_file_path()
{
	std::string save_file_name = zc_get_config("SAVEFILE", "save_filename", "zc.sav");
	return save_file_name;
}

static fs::path get_save_folder_path()
{
	std::string path = zc_get_config("zeldadx", "save_folder", "saves");
	util::legacy_path_to_utf8(path);
	return path;
}

static fs::path get_save_order_path()
{
	return get_save_folder_path() / "order.txt";
}

static fs::path get_backup_folder_path()
{
	return get_save_folder_path() / "backup";
}

static fs::path get_deleted_folder_path()
{
	return get_save_folder_path() / "deleted";
}

static bool move_to_folder(fs::path path, fs::path dir, std::string& err, std::string stem = "", bool force_suffix = false)
{
	std::error_code ec;
	if (!fs::exists(path, ec))
	{
		if (ec)
			err = ec.message();
		else
			err = "File does not exist";
		return false;
	}

	fs::create_directories(dir, ec);
	if (ec)
	{
		err = ec.message();
		return false;
	}

	auto dest = util::create_new_file_path(
		dir,
		stem.empty() ? path.stem().string() : stem,
		path.extension().string(),
		force_suffix);

	fs::copy(path, dest, ec);
	if (ec)
	{
		err = ec.message();
		return false;
	}

	fs::remove(path, ec);
	if (ec)
	{
		err = ec.message();
		return false;
	}

#ifdef __EMSCRIPTEN__
	em_sync_fs();
#endif
	return true;
}

// How many old copies of each save file to keep in the backup folder. Negative means no limit.
static int get_backup_limit()
{
	return zc_get_config("zeldadx", "save_backups", 10);
}

// Finds the backups of a save in its backup folder, and the number each one was given
// (ex: "my-save-backup-007.sav" is 7), sorted from oldest to newest.
static std::vector<std::pair<int, fs::path>> find_backups(const fs::path& dir, const std::string& prefix, const fs::path& extension)
{
	std::vector<std::pair<int, fs::path>> backups;
	std::error_code ec;
	for (auto it = fs::directory_iterator(dir, ec); !ec && it != fs::directory_iterator(); it.increment(ec))
	{
		auto& path = it->path();
		if (path.extension() != extension)
			continue;

		std::string stem = path.stem().string();
		if (!stem.starts_with(prefix) || stem.size() == prefix.size())
			continue;

		std::string number = stem.substr(prefix.size());
		if (number.size() > 9 || !std::all_of(number.begin(), number.end(), [](char c){ return c >= '0' && c <= '9'; }))
			continue;

		backups.emplace_back(std::stoi(number), path);
	}
	std::sort(backups.begin(), backups.end());
	return backups;
}

// Moves a save file into its backup folder, numbered after the newest backup already there.
static void backup_save(const fs::path& save_path)
{
	std::error_code ec;
	if (!fs::exists(save_path, ec))
		return;

	auto dir = get_backup_folder_path() / save_path.stem();
	std::string prefix = save_path.stem().string() + "-backup-";
	fs::create_directories(dir, ec);
	if (ec)
	{
		Z_error("Error making save backup folder: %s\n", ec.message().c_str());
		return;
	}

	auto backups = find_backups(dir, prefix, save_path.extension());
	int number = backups.empty() ? 1 : backups.back().first + 1;
	auto dest = dir / fmt::format("{}{:03}{}", prefix, number, save_path.extension().string());
	// Copy instead of moving if the backup folder is on another drive, or if the save is a link
	// (moving would only move the link).
	bool is_link = fs::is_symlink(save_path, ec);
	if (!is_link)
		fs::rename(save_path, dest, ec);
	if (is_link || ec)
		fs::copy_file(save_path, dest, ec);
	if (ec)
	{
		Z_error("Error backing up save: %s\n", ec.message().c_str());
		// Don't leave part of a copy behind, as it would count as the newest backup.
		std::error_code remove_ec;
		fs::remove(dest, remove_ec);
	}
}

// Deletes the oldest backups of a save, until no more than `limit` are left.
static void prune_backups(const fs::path& save_path, int limit)
{
	if (limit < 0)
		return;

	auto dir = get_backup_folder_path() / save_path.stem();
	std::string prefix = save_path.stem().string() + "-backup-";
	auto backups = find_backups(dir, prefix, save_path.extension());
	for (size_t i = 0; i + limit < backups.size(); i++)
	{
		std::error_code ec;
		fs::remove(backups[i].second, ec);
		if (ec)
			Z_error("Error deleting old save backup: %s\n", ec.message().c_str());
	}
}

static fs::path create_path_for_new_save(gamedata_header* header)
{
    char timestamp[80];
	std::time_t rawtime;
    std::time(&rawtime);
    std::strftime(timestamp,80,"%Y-%m-%d",std::localtime(&rawtime));

	std::string title = header->title;
	if (title.empty())
		title = util::find_filename(header->qstpath.c_str());

	std::string filename_prefix = fmt::format("{}-{}-{}", timestamp, title, header->name);
	util::sanitize(filename_prefix);
	return util::create_new_file_path(get_save_folder_path(), filename_prefix, ".sav").string();
}

// Returns 0 on success, or a number saying which read failed. When the failure has a
// qe_ reason (like qe_version for a file from a newer version), it goes in out_qe_error.
static int32_t read_saves(ReadMode read_mode, PACKFILE* f, std::vector<save_t>& out_saves, int* out_count = nullptr, int32_t* out_qe_error = nullptr)
{
	if (read_mode == ReadMode::Size)
		assert(out_count);

	FFCore.kb_typing_mode = false;
	FFCore.skip_ending_credits = 0;
	word count=0;
	char name[10];
	byte tempbyte = 0;
	int16_t tempshort = 0;
	word tempword = 0;
	word tempword2 = 0;
	word tempword3 = 0;
	dword tempdword = 0;
	int32_t templong = 0;
	int32_t section_id=0;
	word section_version=0;
	dword section_size = 0;
	
	//section id
	if(!p_mgetl(&section_id,f))
		return 1;
	
	//section version info
	if(!p_igetw(&section_version,f))
		return 2;

	if (section_version > V_SAVEGAME)
	{
		if (out_qe_error)
			*out_qe_error = qe_version;
		return 2;
	}
	
	if(!read_deprecated_section_cversion(f))
		return 3;
	
	if(section_version < 11) //Sorry!
	{
		//Currently unsupported
		return 1;
	}
	
	//section size
	if(!p_igetl(&section_size,f))
		return 4;
	
	if(!p_igetw(&count,f))
		return 5;

	if (out_count)
		*out_count = count;
	if (read_mode == ReadMode::Size)
		return 0;

	for (int32_t i = 0; i < count; i++)
	{
		auto& save = out_saves.emplace_back();
		save.index = out_saves.size() - 1;
		save.game = new gamedata();
		save.header = &save.game->header;
		gamedata& game = *save.game;

		if(!p_getstr(name,9,f))
			return 6;
		
		game.set_name(name);
		
		if(!p_getc(&tempbyte,f))
			return 7;
		
		game.set_quest(tempbyte);
		
		if(section_version<3)
		{
			if(!p_igetw(&tempword,f))
				return 8;
			
			game.set_counter(tempword, 0);
			game.set_dcounter(tempword, 0);
			
			if(!p_igetw(&tempword,f))
				return 9;
			
			game.set_maxcounter(tempword, 0);
			
			if(!p_igetw(&tempshort,f))
				return 10;
			
			game.set_dcounter(tempshort, 1);
			
			if(!p_igetw(&tempword,f))
				return 11;
			
			game.set_counter(tempword, 1);
			
			if(!p_igetw(&tempword,f))
				return 12;
			
			game.set_counter(tempword, 3);
			game.set_dcounter(tempword, 3);
		}
		
		if(!p_igetw(&tempword,f))
			return 13;
		
		game.set_deaths(tempword);
		
		if(section_version<3)
		{
			if(!p_getc(&tempbyte,f))
				return 14;
			
			game.set_counter(tempbyte, 5);
			game.set_dcounter(tempbyte, 5);
			
			if(!p_getc(&tempbyte,f))
				return 15;
			
			game.set_maxcounter(tempbyte, 2);
		}
		
		if(section_version<4)
		{
			if(!p_getc(&tempbyte,f))
				return 16;
			
			game.set_wlevel(tempbyte);
		}
		
		if(!p_getc(&tempbyte,f))
			return 17;
		
		if (section_version < 24) tempbyte = (tempbyte ? DIDCHEAT_BIT : 0);
		game._cheat = tempbyte;
		
		if (section_version < 49)
		{
			game.items_owned.clear();
			for(int32_t j=0; j<256; j++)
			{
				if(!p_getc(&tempbyte, f))
					return 18;
				
				if (tempbyte)
					game.set_item_no_flush(j, true);
			}
		}
		else if (!p_getbitstr(&game.items_owned, f))
			return 18;
		
		size_t versz = section_version<31 ? 9 : 16;
		if(!p_getstr(game.version,versz,f))
			return 20;

		if (!p_getstr(&game.header.title,65,f))
			return 21;
		
		if(!p_getc(&tempbyte,f))
			return 22;
		
		game.set_hasplayed(tempbyte);
		
		if(!p_igetl(&tempdword,f))
			return 23;
		
		game.set_time(tempdword);
		
		if(!p_getc(&tempbyte,f))
			return 24;
		
		game.set_timevalid(tempbyte);
		
		if(section_version >= 46)
		{
			if(!p_getbvec(&game.lvlitems,f))
				return 25;
		}
		else if(section_version >= 37)
		{
			bounded_vec<word,byte> tmpbvec{game.lvlitems.size()};
			if(!p_getbvec(&tmpbvec,f))
				return 25;
			for(dword q = 0; q < tmpbvec.capacity(); ++q)
				game.lvlitems[q] = word(tmpbvec[q]);
		}
		else if(section_version <= 5)
		{
			for(int32_t j=0; j<OLDMAXLEVELS; ++j)
				if(!p_getc(&(game.lvlitems[j]),f))
					return 25;
		}
		else
		{
			for(int32_t j=0; j<MAXLEVELS; ++j)
				if(!p_getc(&(game.lvlitems[j]),f))
					return 25;
		}
		
		if(section_version<4)
		{
			if(!p_getc(&tempbyte,f))
				return 26;
			
			game.set_HCpieces(tempbyte);
		}
		
		if(!p_getc(&tempbyte,f))
			return 27;
		
		game.set_continue_scrn(tempbyte);
		
		if(section_version <= 5)
		{
			if(!p_getc(&tempbyte,f))
				return 28;
			
			game.set_continue_dmap(tempbyte);
		}
		else
		{
			if(!p_igetw(&tempword,f))
				return 28;
			
			game.set_continue_dmap(tempword);
		}
		
		if(section_version<3)
		{
			if(!p_igetw(&tempword,f))
				return 29;
			
			game.set_counter(tempword, 4);
			
			if(!p_igetw(&tempword,f))
				return 30;
			
			game.set_maxcounter(tempword, 4);
			
			if(!p_igetw(&tempshort,f))
				return 31;
			
			game.set_dcounter(tempshort, 4);
		}
		
		if(section_version<4)
		{
			if(!p_getc(&tempbyte,f))
				return 32;
			
			game.set_magicdrainrate(tempbyte);
			
			if(!p_getc(&tempbyte,f))
				return 33;
			
			game.set_canslash(tempbyte);
		}
		
		if(section_version <= 5)
		{
			for(int32_t j=0; j<OLDMAXDMAPS; ++j)
				if(!p_getc(&(game.visited[j]),f))
					return 34;
			
			for(int32_t j=0; j<OLDMAXDMAPS*64; ++j)
			{
				byte tempBMaps[OLDMAXDMAPS*64] = {0};
				for(int32_t j=0; j<OLDMAXDMAPS*64; ++j)
					if(!p_getc(&(tempBMaps[j]),f))
						return 35;
				game.bmaps.clear();
				for(int32_t dm = 0; dm < OLDMAXDMAPS; ++dm)
				{
					for(int32_t scr = 0; scr < 128; ++scr)
					{
						int32_t di = (dm<<7) + (scr & 0x70) + (scr&15)-(DMaps[dm].type==dmOVERW ? 0 : DMaps[dm].xoff); //New Calculation
						if(((unsigned)((scr&15)-DMaps[dm].xoff)) > 7) 
							continue;
						int32_t si = ((dm-1)<<6) + ((scr>>4)<<3) + ((scr&15)-DMaps[dm].xoff); //Old Calculation
						if(si < 0)
						{
							game.bmaps[di] = game.visited[512+si]&0x8F; //Replicate bug; OOB indexes
							continue;
						}
						game.bmaps[di] = tempBMaps[si]&0x8F;
					}
				}
			}
		}
		else
		{
			for(int32_t j=0; j<MAXDMAPS; ++j)
				if(!p_getc(&(game.visited[j]),f))
					return 34;
			
			if(section_version < 17)
			{
				byte tempBMaps[MAXDMAPS*64] = {0};
				for(int32_t j=0; j<MAXDMAPS*64; ++j)
					if(!p_getc(&(tempBMaps[j]),f))
						return 35;
				game.bmaps.clear();
				for(int32_t dm = 0; dm < MAXDMAPS; ++dm)
				{
					for(int32_t scr = 0; scr < 128; ++scr)
					{
						int32_t di = (dm<<7) + (scr & 0x70) + (scr&15)-(DMaps[dm].type==dmOVERW ? 0 : DMaps[dm].xoff); //New Calculation
						if(((unsigned)((scr&15)-DMaps[dm].xoff)) > 7) 
							continue;
						int32_t si = ((dm-1)<<6) + ((scr>>4)<<3) + ((scr&15)-DMaps[dm].xoff); //Old Calculation
						if(si < 0)
						{
							game.bmaps[di] = game.visited[512+si]&0x8F; //Replicate bug; OOB indexes
							continue;
						}
						game.bmaps[di] = tempBMaps[si]&0x8F;
					}
				}
			}
			else if(section_version < 37)
			{
				for(int32_t j=0; j<MAXDMAPS*128; ++j)
					if(!p_getc(&(game.bmaps[j]),f))
						return 35;
			}
		}
		
		if(section_version < 37)
		{
			word tmpw;
			for(int32_t j=0; j<MAXSCRSNORMAL; j++)
			{
				if(!p_igetw(&tmpw,f))
					return 36;
				game.maps[screen_state_index_t{j}] = tmpw;
			}
			for(int32_t j=0; j<MAXSCRSNORMAL; ++j)
				if(!p_getc(&(game.guys[screen_state_index_t{j}]),f))
					return 37;
		}
		else
		{
			if(!p_getbvec(&game.bmaps, f))
				return 35;
			if(section_version < 45)
			{
				bounded_vec<dword,word> tmpbvec{game.maps.size()};
				if(!p_getbvec(&tmpbvec, f))
					return 36;
				game.maps.clear();
				for(dword q = 0; q < tmpbvec.capacity(); ++q)
					game.maps[screen_state_index_t(q)] = tmpbvec[q];
			}
			else
			{
				if(!p_getbvec(&game.maps, f))
					return 36;
			}
			if(!p_getbvec(&game.guys, f))
				return 37;
		}
		

		if (!p_getwstr(&game.header.qstpath, f))
			return 38;

		// Convert path separators so save files work across platforms (hopefully)
		util::regulate_path(game.header.qstpath);
		util::legacy_path_to_utf8(game.header.qstpath);

		if (section_version >= 53)
		{
			if(!p_getwstr(&game.header.qst_hash,f))
				return 39;
			if(!p_igetl(&game.header.qst_file_size,f))
				return 39;
		}

		if(!pfread(game.header.icon,sizeof(game.header.icon),f))
			return 40;
		
		if(!pfread(game.header.pal,sizeof(game.header.pal),f))
			return 41;

		// Masked for damaged files (see readcolordata).
		if (section_version < 42)
			for (int i = 0; i < sizeof(game.header.pal); i++)
				game.header.pal[i] = _rgb_scale_6[game.header.pal[i] & 63];

		if(section_version < 37)
		{
			const int max = section_version <= 5 ? OLDMAXLEVELS : MAXLEVELS;
			for(int q = 0; q < max; ++q)
				if(!p_getc(&(game.lvlkeys[q]),f))
					return 42;
		}
		else
		{
			if(!p_getbvec(&game.lvlkeys, f))
				return 42;
		}
		
		if(section_version>1)
		{
			if(section_version >= 37)
			{
				if(!p_getbmap(&game.screen_d,f))
					return 43;
			}
			else
			{
				size_t num_mi = MAX_MI;
				if(section_version <= 5)
					num_mi = OLDMAXDMAPS*64;
				else if(section_version < 10)
					num_mi = MAXDMAPS*64;
				for(int32_t j=0; j<num_mi; j++)
					for(int32_t k=0; k<8; k++)
						if(!p_igetl(&game.screen_d[j][k],f))
							return 43;
			}
			if ( (section_version >= 12 && quest_format[vZelda] >= 0x253) || section_version >= 16)
			/* 2.53.1 also have a v12 for this section. 
			I needed to path this to ensure that the s_v is specific to the build.
			I also skipped 13 to 15 so that 2.53.1 an use these if needed with the current patch. -Z
			*/
			{
				for(int32_t j=0; j<MAX_GLOBAL_VARIABLES; j++)
					if(!p_igetl(&game.global_d[j],f))
						return 45;
			}
			else
			{
				for(int32_t j=0; j<256; j++)
					if(!p_igetl(&game.global_d[j],f))
						return 45;
			}
		}

		if (section_version >= 41)
		{
			for (int32_t j=0; j<MAX_GLOBAL_VARIABLES; j++)
			{
				word type;
				if (!p_igetw(&type,f))
					return 45;
				game.global_d_types[j] = (script_object_type)type;
			}
		}

		if(section_version>2) //read counters
		{
			word num_ctr = 32;
			if(section_version > 32)
			{
				if(!p_igetw(&num_ctr,f))
					return 109;
			}
			for(int32_t j=0; j<num_ctr; j++)
			{
				if(!p_igetw(&tempword,f))
					return 46;
				
				game.set_counter(tempword, j);
				
				if(!p_igetw(&tempword,f))
					return 47;
				
				game.set_maxcounter(tempword, j);
				
				if(!p_igetw(&tempshort,f))
					return 48;
				
				game.set_dcounter(tempshort, j);
			}
			for(auto j = num_ctr; j < MAX_COUNTERS; ++j)
			{
				game.set_counter(0,j);
				game.set_maxcounter(0,j);
				game.set_dcounter(0,j);
			}
		}
		
		if(section_version>19)
		{
			for(int32_t j=0; j<256; j++)
			{
				if(!p_igetl(&templong,f))
					return 49;
				
				game.set_generic(templong, j);
			}
		}
		else if(section_version>3)
		{
			for(int32_t j=0; j<256; j++)
			{
				if(!p_getc(&tempbyte,f))
					return 49;
				
				game.set_generic(tempbyte, j);
			}
		}
		if(section_version < 37)
		{
			if(!game.get_cont_percent())
				game.set_cont_hearts(game.get_cont_hearts()*game.get_hp_per_heart());
		}
		if (section_version < 38)
		{
			game.set_spriteflickerspeed(1);
		}

		game.header.life = game.get_life();
		game.header.maxlife = game.get_maxlife();
		game.header.hp_per_heart_container = game.get_hp_per_heart();

		if (read_mode == ReadMode::Header && count == 1)
			return 0;

		if(section_version >= 34)
		{
			if(!p_igetw(&game.awpn,f))
				return 109;
			if(!p_igetw(&game.bwpn,f))
				return 110;
		}
		else if(section_version>6)
		{
			if(!p_getc(&tempbyte, f))
				return 58;
			game.awpn = tempbyte<<8;
			if(!p_getc(&tempbyte,f))
				return 59;
			game.bwpn = tempbyte<<8;
		}
		else
		{
			game.awpn = 255;
			game.bwpn = 255;
		}
		
		//First we get the size of the vector
		if(!p_igetl(&tempdword, f))
			return 53;
			
		if(tempdword != 0) //Might not be any at all
		{
			//Then we allocate the vector
			// The number of old-style global arrays. Scripts can't make more than this.
			if(tempdword > MAX_ZSCRIPT_INT)
				return 53;
			game.globalRAM.resize(tempdword);
			
			for(dword j = 0; j < game.globalRAM.size(); j++)
			{
				ZScriptArray& a = game.globalRAM[j];
				
				//We get the size of each container
				if(!p_igetl(&tempdword, f))
					return 54;

				if (section_version >= 41)
				{
					word type;
					if(!p_igetw(&type, f))
						return 119;
					a.setObjectType((script_object_type)type);
				}
	
				//We allocate the container
				if(tempdword > MAX_SAVED_ARRAY_SIZE)
					return 54;
				a.Resize(tempdword);
				a.setValid(true); //should always be valid

				//And then fill in the contents
				for(dword k = 0; k < a.Size(); k++)
					if(!p_igetl(&(a[k]), f))
						return 55;
			}
		}
		if((section_version > 11 && quest_format[vZelda] < 0x255) || (section_version > 15 && quest_format[vZelda] >= 0x255))
		{
			if(!p_igetw(&tempword2, f))
				return 56;
			
			game.forced_awpn = tempword2;
			
			if(!p_igetw(&tempword3, f))
				return 57;
			
			game.forced_bwpn = tempword3;
		}
		else
		{
			game.forced_awpn = -1;
			game.forced_bwpn = -1;
		}
		if(section_version >= 34)
		{
			if(!p_igetw(&game.forced_xwpn,f))
				return 114;
			if(!p_igetw(&game.forced_ywpn,f))
				return 115;
			if(!p_igetw(&game.xwpn,f))
				return 111;
			if(!p_igetw(&game.ywpn,f))
				return 112;
		}
		else if (section_version > 17)
		{
			if(!p_getc(&tempbyte, f))
				return 58;
			game.xwpn = tempbyte<<8;
			if(!p_getc(&tempbyte,f))
				return 59;
			game.ywpn = tempbyte<<8;
			if(!p_igetw(&game.forced_xwpn, f))
				return 60;
			
			if(!p_igetw(&game.forced_ywpn, f))
				return 61;
		}
		else
		{
			game.xwpn = 0;
			game.ywpn = 0;
			game.forced_xwpn = -1;
			game.forced_ywpn = -1;
		}
		
		if(section_version >= 37)
		{
			if(!p_getbvec(&game.lvlswitches,f))
				return 62;
		}
		else if(section_version >= 19)
		{
			for(int32_t j=0; j<MAXLEVELS; ++j)
				if(!p_igetl(&(game.lvlswitches[j]),f))
					return 62;
		}
		
		if(section_version >= 49)
		{
			if (!p_getbitstr(&game.item_messages_played, f))
				return 63;
		}
		else if(section_version >= 21)
		{
			game.item_messages_played.clear();
			for(int32_t j=0; j<256; ++j)
			{
				if(!p_getc(&tempbyte, f))
					return 63;
				if (tempbyte)
					game.item_messages_played.set(j, true);
			}
		}
		else 
		{
			game.item_messages_played.clear();
		}
		if(section_version >= 22)
		{
			for(int32_t j=0; j<NUM_BOTTLE_SLOTS; ++j)
				if(!p_getc(&(game.bottleSlots[j]),f))
					return 64;
		}
		else 
		{
			memset(game.bottleSlots, 0, sizeof(game.bottleSlots));
		}
		if(section_version >= 23)
		{
			if(!p_igetw(&(game.saved_mirror_portal.destdmap), f))
				return 65;
			if(!p_igetw(&(game.saved_mirror_portal.srcdmap), f))
				return 66;
			if(!p_getc(&(game.saved_mirror_portal.srcscr),f))
				return 67;
			if(section_version >= 32)
			{
				if(!p_getc(&(game.saved_mirror_portal.destscr),f))
					return 67;
			}
			else game.saved_mirror_portal.destscr = game.saved_mirror_portal.srcscr;
			if(!p_igetl(&(game.saved_mirror_portal.x), f))
				return 68;
			if(!p_igetl(&(game.saved_mirror_portal.y), f))
				return 69;
			if (section_version < 48)
			{
				if(!p_getc(&tempbyte,f))
					return 70;
				game.saved_mirror_portal.sfx = tempbyte;
			}
			else
			{
				if(!p_igetw(&(game.saved_mirror_portal.sfx),f))
					return 70;
			}
			if(!p_igetl(&(game.saved_mirror_portal.warpfx), f))
				return 71;
			if(!p_igetw(&(game.saved_mirror_portal.spr), f))
				return 72;
		}
		else game.saved_mirror_portal.clear();
		
		game.clear_genscript();
		
		word num_gen_scripts;
		if(section_version >= 25)
		{
			if(section_version < 37)
			{
				byte dummybyte;
				if(!p_igetw(&num_gen_scripts, f))
					return 73;
				if(num_gen_scripts > game.gen_exitState.size())
					return 73;
				for(size_t q=0; q<num_gen_scripts; q++)
				{
					if(!p_getc(&dummybyte,f))
						return 74;
					game.gen_doscript.set(q, dummybyte!=0);
					if(!p_igetw(&(game.gen_exitState[q]),f))
						return 75;
					if(!p_igetw(&(game.gen_reloadState[q]),f))
						return 76;
					for(size_t ind = 0; ind < 8; ++ind)
						if(!p_igetl(&(game.gen_initd[q][ind]),f))
							return 77;
					int32_t sz;
					if(!p_igetl(&sz,f))
						return 78;
					game.gen_data[q].resize(sz);
					for(auto ind = 0; ind < sz; ++ind)
						if(!p_igetl(&(game.gen_data[q][ind]),f))
							return 79;
				}
			}
			else
			{
				if(!p_getbitstr(&game.gen_doscript, f))
					return 73;
				if(!p_getbmap(&game.gen_exitState, f))
					return 73;
				if(!p_getbmap(&game.gen_reloadState, f))
					return 73;
				if(!p_getbmap(&game.gen_initd, f))
					return 73;
				if(!p_getbmap(&game.gen_eventstate, f))
					return 73;
				if(!p_getbmap(&game.gen_data, f))
					return 73;
			}
		}
		
		
		if(section_version >= 37)
		{
			if(!p_getbmap(&game.xstates,f))
				return 78;
		}
		else if(section_version >= 26)
		{
			for(int32_t j=0; j<MAXSCRSNORMAL; j++)
				if(!p_igetl(&(game.xstates[screen_state_index_t{j}]),f))
					return 78;
		}
		
		if(section_version >= 27 && section_version < 37)
		{
			for(size_t q=0; q<num_gen_scripts; q++)
			{
				if(!p_igetl(&game.gen_eventstate[q],f))
					return 78;
			}
		}
		if(section_version >= 37)
		{
			if(!p_getbmap(&game.gswitch_timers,f))
				return 79;
		}
		else if(section_version >= 28)
		{
			for(size_t q = 0; q < NUM_GSWITCHES; ++q)
				if(!p_igetl(&game.gswitch_timers[q],f))
					return 79;
		}
		
		if(section_version >= 29)
		{
			if (!p_getwstr(&game.header.replay_file, f))
				return 80;
			util::legacy_path_to_utf8(game.header.replay_file);
		}
		else
		{
			game.header.replay_file = "";
		}

		if(section_version >= 30)
		{
			uint32_t sz;
			if(!p_igetl(&sz,f))
				return 83;
			for(uint32_t objind = 0; objind < sz; ++objind)
			{
				saved_user_object s_ob{};

				if(!p_igetl(&s_ob.obj.id,f))
					return 84;
				//user_object
				user_object& obj = s_ob.obj;
				if(!p_getc(&tempbyte,f))
					return 85;
				bool reserved = tempbyte!=0;

				if (section_version >= 43)
				{
					if(!p_getc(&tempbyte,f))
						return 85;

					obj.global = tempbyte!=0;
				}

				//Don't need to save owned_type,owned_i?
				uint32_t datsz;
				if(!p_igetl(&datsz,f))
					return 86;
				for(uint32_t q = 0; q < datsz; ++q)
				{
					if(!p_igetl(&templong,f))
						return 87;
					obj.data.push_back(templong);
				}
				if(!p_igetl(&obj.owned_vars,f))
					return 88;
				// The member variables come first in the data; the rest are arrays it owns.
				if(obj.owned_vars > obj.data.size())
					return 88;
				if (section_version >= 41)
				{
					std::vector<word> types;
					if (!p_getwvec(&types, f))
						return 119;
					for (auto type : types)
						obj.var_types.push_back((script_object_type)type);
				}
				//scr_func_exec
				scr_func_exec& exec = obj.destruct;
				if(!p_igetl(&exec.pc,f))
					return 89;
				if(!p_igetl(&exec.thiskey,f))
					return 90;
				if(!p_igetl(&exec.type,f))
					return 91;
				if(!p_igetl(&exec.i,f))
					return 92;
				if(!p_igetw(&exec.script,f))
					return 93;
				if(!p_getwstr(&exec.name,f))
					return 94;
				//array data map
				auto& map = s_ob.held_arrays;
				uint32_t arrcount;
				if(!p_igetl(&arrcount,f))
					return 95;
				for(uint32_t ind = 0; ind < arrcount; ++ind)
				{
					int32_t arr_index;
					if(!p_igetl(&arr_index,f))
						return 96;
					
					uint32_t arrsz;
					if(!p_igetl(&arrsz,f))
						return 97;

					word type = 0;
					if (section_version >= 41)
					{
						if(!p_igetw(&type, f))
							return 99;
					}

					ZScriptArray zsarr;
					if(arrsz > MAX_SAVED_ARRAY_SIZE)
						return 97;
					zsarr.Resize(arrsz);
					zsarr.setObjectType((script_object_type)type);
					zsarr.setValid(true); //should always be valid
					for(uint32_t q = 0; q < arrsz; ++q)
					{
						if(!p_igetl(&templong,f))
							return 98;
						zsarr[q] = templong;
					}
					map[arr_index] = zsarr;
				}

				if (reserved)
					game.compat_saved_user_objects.emplace_back(s_ob);
			}
		}
		if(section_version >= 32)
		{
			uint32_t sz;
			if(!p_igetl(&sz,f))
				return 99;
			for(uint32_t q = 0; q < sz; ++q)
			{
				savedportal& p = game.user_portals.emplace_back();
				if(!p_igetw(&(p.destdmap), f))
					return 100;
				if(!p_igetw(&(p.srcdmap), f))
					return 101;
				if(!p_getc(&(p.srcscr),f))
					return 102;
				if(!p_getc(&(p.destscr),f))
					return 103;
				if(!p_igetl(&(p.x), f))
					return 104;
				if(!p_igetl(&(p.y), f))
					return 105;
				if (section_version < 48)
				{
					if(!p_getc(&tempbyte,f))
						return 106;
					p.sfx = tempbyte;
				}
				else
				{
					if(!p_igetw(&(p.sfx),f))
						return 106;
				}
				if(!p_igetl(&(p.warpfx), f))
					return 107;
				if(!p_igetw(&(p.spr), f))
					return 108;
			}
		}
		if(section_version >= 35)
		{
			if(section_version < 37)
			{
				for(int q = 0; q < itype_max; ++q)
					if(!p_igetw(&game.OverrideItems[q],f))
						return 113;
			}
			else if(!p_getbmap(&game.OverrideItems,f))
				return 113;
		}
		if(section_version == 36)
		{
			uint32_t num_used_mapscr_data;
			if(!p_igetl(&num_used_mapscr_data,f))
				return 114;
			vector<int32_t> tmpvec;
			for(size_t q = 0; q < num_used_mapscr_data; ++q)
			{
				if(!p_getlvec(&tmpvec,f))
					return 115;
				game.screen_data[q] = tmpvec;
			}
		}
		else if(section_version > 36)
			if(!p_getbmap(&game.screen_data, f))
				return 115;
		if(section_version > 38)
			if(!p_getbmap(&game.xdoors, f))
				return 116;
		if(section_version > 39)
		{
			if(!p_getc(&game.swim_mult,f))
				return 117;
			if(!p_getc(&game.swim_div,f))
				return 118;
		}
		if(section_version > 43)
		{
			if(!p_igetl(&tempdword, f))
				return 119;

			if(tempdword > MAX_SCRIPT_ARRAYS)
				return 119;
			game.script_arrays.resize(tempdword);

			for(dword j = 0; j < game.script_arrays.size(); j++)
			{
				auto& array = game.script_arrays[j];
				auto& a = array.arr;

				if(!p_igetl(&array.id, f))
					return 54;

				if(!p_getc(&tempbyte,f))
					return 85;

				array.global = tempbyte!=0;

				// internal_id
				// This was actually a mistake. I didn't meant to write this field. But I added a
				// read here because I accidentally shipped a prerelease that wrote this field, so
				// this will unbreak those saves.
				// game_data::save_script_objects never saves these arrays, so this will always be 0.
				if(!p_getc(&tempbyte,f))
					return 85;

				//We get the size of each container
				if(!p_igetl(&tempdword, f))
					return 54;

				word type;
				if(!p_igetw(&type, f))
					return 119;
				a.setObjectType((script_object_type)type);

				//We allocate the container
				if(tempdword > MAX_SAVED_ARRAY_SIZE)
					return 119;
				a.Resize(tempdword);
				a.setValid(true); //should always be valid

				if (type == (int)script_object_type::untyped)
				{
					std::vector<byte> bytes;
					if (!p_getlvec(&bytes, f))
						return 121;

					array.untyped_array_types.resize(bytes.size());
					std::memcpy(array.untyped_array_types.data(), bytes.data(), bytes.size() * sizeof(script_object_type));
				}

				//And then fill in the contents
				for(dword k = 0; k < a.Size(); k++)
					if(!p_igetl(&(a[k]), f))
						return 55;
			}

			if(!p_igetl(&tempdword, f))
				return 120;

			if(tempdword > MAX_USER_OBJECTS)
				return 120;
			game.script_objects.resize(tempdword);

			for(dword j = 0; j < game.script_objects.size(); j++)
			{
				auto& obj = game.script_objects[j];
				if(!p_igetl(&obj.id,f))
					return 84;

				if(!p_getc(&tempbyte,f))
					return 85;

				obj.global = tempbyte!=0;

				uint32_t datsz;
				if(!p_igetl(&datsz,f))
					return 86;

				for(uint32_t q = 0; q < datsz; ++q)
				{
					if(!p_igetl(&templong,f))
						return 87;
					obj.data.push_back(templong);
				}
				if(!p_igetl(&obj.owned_vars,f))
					return 88;
				// The member variables come first in the data; the rest are arrays it owns.
				if(obj.owned_vars > obj.data.size())
					return 88;
				if (section_version >= 41)
				{
					std::vector<word> types;
					if (!p_getwvec(&types, f))
						return 119;
					for (auto type : types)
						obj.var_types.push_back((script_object_type)type);
				}
				//scr_func_exec
				scr_func_exec& exec = obj.destruct;
				if(!p_igetl(&exec.pc,f))
					return 89;
				if(!p_igetl(&exec.thiskey,f))
					return 90;
				if(!p_igetl(&exec.type,f))
					return 91;
				if(!p_igetl(&exec.i,f))
					return 92;
				if(!p_igetw(&exec.script,f))
					return 93;
				if(!p_getwstr(&exec.name,f))
					return 94;
			}
		}
		
		if (section_version < 47)
		{
			game.set_item_spawn_flicker(zinit.item_spawn_flicker);
			game.set_item_timeout_dur(zinit.item_timeout_dur);
			game.set_item_timeout_flicker(zinit.item_timeout_flicker);
			game.set_item_flicker_speed(zinit.item_flicker_speed);
		}
		
		if (section_version > 49)
		{
			if(!p_getbmap(&game.pos_states,f))
				return 121;
			if(!p_getbmap(&game.ffcpos_states,f))
				return 122;
		}

		if (section_version > 50)
		{
			if(!p_igetl(&tempdword, f))
				return 123;

			if(tempdword > MAX_USER_STACKS)
				return 123;
			game.script_stacks.resize(tempdword);

			for(dword j = 0; j < game.script_stacks.size(); j++)
			{
				auto& st = game.script_stacks[j];

				if(!p_igetl(&st.id, f))
					return 124;

				if(!p_getc(&tempbyte,f))
					return 125;
				st.global = tempbyte!=0;

				std::vector<int32_t> values;
				if(!p_getlvec(&values, f))
					return 126;
				st.theStack.assign(values.begin(), values.end());

				std::vector<byte> types;
				if (!p_getlvec(&types, f))
					return 128;
				for (auto type : types)
					st.object_types.push_back((script_object_type)type);
				// Keep the type bookkeeping aligned with the values.
				st.object_types.resize(st.theStack.size(), script_object_type::none);
			}
		}
		
		if (section_version > 51)
		{
			if (!p_getbmap(&game.gen_inst_init, f))
				return 129;
		}

		if (section_version > 53)
		{
			if(!p_igetl(&tempdword, f))
				return 130;

			// Many slots can hold the same object, so the object limits don't cap this.
			if(tempdword > MAX_SAVED_ARRAY_SIZE)
				return 130;
			game.engine_object_slots.resize(tempdword);
			for (auto& [slot, type] : game.engine_object_slots)
			{
				byte storage, object_type;
				if (!p_getc(&storage, f))
					return 131;
				if (!p_igetl(&slot.key, f))
					return 132;
				if (!p_igetl(&slot.index, f))
					return 133;
				if (!p_getc(&object_type, f))
					return 134;
				slot.storage = (engine_object_storage)storage;
				type = (script_object_type)object_type;
			}
		}

		game.normalize();
	}
	
	return 0;
}

// The form a quest path takes in a save file: relative to the quest directory
// when the quest lives under it, and always with forward slashes, so the save
// file keeps working when moved to another installation or platform.
static std::string portable_qstpath(std::string path)
{
	if (!util::is_relative_path(path))
	{
		fs::path quest_dir = fs::current_path() / fs::path(qstdir);
		if (util::is_subpath_of(quest_dir, path))
			path = fs::relative(path, quest_dir).string();
	}
	std::replace(path.begin(), path.end(), '\\', '/');
	return path;
}

static int32_t write_save(PACKFILE* f, save_t* save)
{
	gamedata& game = *save->game;

	int32_t section_id=ID_SAVEGAME;
	int32_t section_version=V_SAVEGAME;
	int32_t section_size=0;
	game.normalize();
	
	//section id
	if(!p_mputl(section_id,f))
		return 1;
	
	//section version info
	if(!p_iputw(section_version,f))
		return 2;
	
	if(!write_deprecated_section_cversion(section_version,f))
		return 3;
	
	//section size
	if(!p_iputl(section_size,f))
		return 4;
	
	word qstpath_len=0;

	// save count
	if(!p_iputw(1, f))
		return 5;

	std::string qstpath_out = portable_qstpath(game.header.qstpath);
	qstpath_len=qstpath_out.length();
	
	if(!p_putstr(game.get_name(),9,f))
		return 6;
	
	if(!p_putc(game.get_quest(),f))
		return 7;
	
	if(!p_iputw(game.get_deaths(),f))
		return 13;
	
	if(!p_putc(game._cheat,f))
		return 17;
	
	if(!p_putbitstr(game.items_owned, f))
		return 18;
	
	if(!pfwrite(game.version,16,f))
		return 20;

	if(!pfwrite(game.header.title.c_str(),65,f))
		return 21;
	
	if(!p_putc(game.get_hasplayed(),f))
		return 22;
	
	if(!p_iputl(game.get_time(),f))
		return 23;
	
	if(!p_putc(game.get_timevalid(),f))
		return 24;
	
	if(!p_putbvec(game.lvlitems,f))
		return 25;
	
	if(!p_putc(game.get_continue_scrn(),f))
		return 27;
	
	if(!p_iputw(game.get_continue_dmap(),f))
		return 28;
	
	if(!pfwrite(game.visited,MAXDMAPS,f))
		return 34;
	
	if(!p_putbvec(game.bmaps,f))
		return 35;
	if(!p_putbvec(game.maps,f))
		return 36;
	if(!p_putbvec(game.guys,f))
		return 37;
	
	if(!p_iputw(qstpath_len,f))
		return 38;
	
	if(!pfwrite(qstpath_out.data(),qstpath_len,f))
		return 39;

	if(!p_putwstr(game.header.qst_hash,f))
		return 39;

	if(!p_iputl(game.header.qst_file_size,f))
		return 39;
	
	if(!pfwrite(game.header.icon,sizeof(game.header.icon),f))
		return 40;
	
	if(!pfwrite(game.header.pal,sizeof(game.header.pal),f))
		return 41;
	
	if(!p_putbvec(game.lvlkeys,f))
		return 42;
	
	if(!p_putbmap(game.screen_d,f))
		return 43;
	
	for(int32_t j=0; j<MAX_GLOBAL_VARIABLES; j++)
		if(!p_iputl(game.global_d[j],f))
			return 44;

	for(int32_t j=0; j<MAX_GLOBAL_VARIABLES; j++)
		if(!p_iputw((word)game.global_d_types[j],f))
			return 121;

	word num_ctr = 0;
	for(auto c = MAX_COUNTERS-1; c >= 0; --c)
	{
		//Find the last counter that isn't unused
		if(game.get_counter(c) || game.get_maxcounter(c) || game.get_dcounter(c))
		{
			num_ctr = c+1;
			break;
		}
	}
	if(!p_iputw(num_ctr, f))
		return 109;
	for(int32_t j=0; j<num_ctr; j++)
	{
		if(!p_iputw(game.get_counter(j), f))
			return 45;
		
		if(!p_iputw(game.get_maxcounter(j), f))
			return 46;
		
		if(!p_iputw(game.get_dcounter(j), f))
			return 47;
	}
	
	for(int32_t j=0; j<256; j++)
		if(!p_iputl(game.get_generic(j), f))
			return 48;
	
	if(!p_iputw(game.awpn, f))
		return 49;
	
	if(!p_iputw(game.bwpn, f))
		return 50;
	
	// For quests compiled with GC arrays (3.0+), this will be 0.
	//First we put the size of the vector
	if(!p_iputl(game.globalRAM.size(), f))
		return 51;
		
	for(dword j = 0; j < game.globalRAM.size(); j++)
	{
		ZScriptArray& a = game.globalRAM[j];
		
		//Then we put the size of each container
		if(!p_iputl(a.Size(), f))
			return 52;

		if(!p_iputw((word)a.ObjectType(), f))
			return 52;
			
		//Followed by its contents
		for(dword k = 0; k < a.Size(); k++)
			if(!p_iputl(a[k], f))
				return 53;
	}
	if(!p_iputw(game.forced_awpn, f))
		return 54;
	
	if(!p_iputw(game.forced_bwpn, f))
		return 55;

	if(!p_iputw(game.forced_xwpn, f))
		return 56;
	
	if(!p_iputw(game.forced_ywpn, f))
		return 57;
	if(!p_iputw(game.xwpn, f))
		return 58;
	if(!p_iputw(game.ywpn, f))
		return 59;
	if(!p_putbvec(game.lvlswitches,f))
		return 60;
	if(!p_putbitstr(game.item_messages_played,f))
		return 61;
	if(!pfwrite(game.bottleSlots,NUM_BOTTLE_SLOTS*sizeof(byte),f))
		return 62;
	if(!p_iputw(game.saved_mirror_portal.destdmap, f))
		return 63;
	if(!p_iputw(game.saved_mirror_portal.srcdmap, f))
		return 64;
	if(!p_putc(game.saved_mirror_portal.srcscr,f))
		return 65;
	if(!p_putc(game.saved_mirror_portal.destscr,f))
		return 109;
	if(!p_iputl(game.saved_mirror_portal.x, f))
		return 66;
	if(!p_iputl(game.saved_mirror_portal.y, f))
		return 67;
	if(!p_iputw(game.saved_mirror_portal.sfx,f))
		return 68;
	if(!p_iputl(game.saved_mirror_portal.warpfx, f))
		return 69;
	if(!p_iputw(game.saved_mirror_portal.spr, f))
		return 70;
	
	if(!p_putbitstr(game.gen_doscript, f))
		return 72;
	if(!p_putbmap(game.gen_exitState, f))
		return 73;
	if(!p_putbmap(game.gen_reloadState, f))
		return 74;
	if(!p_putbmap(game.gen_initd, f))
		return 75;
	if(!p_putbmap(game.gen_eventstate, f))
		return 76;
	if(!p_putbmap(game.gen_data, f))
		return 77;
	
	if(!p_putbmap(game.xstates,f))
		return 78;
	if(!p_putbmap(game.gswitch_timers,f))
		return 79;
	if (!p_putwstr(game.header.replay_file, f))
		return 81;

	// For quests compiled with GC arrays (3.0+), this will be 0.
	uint32_t sz = game.compat_saved_user_objects.size();
	if(!p_iputl(sz,f))
		return 83;

	for(saved_user_object const& s_ob : game.compat_saved_user_objects)
	{
		if(!p_iputl(s_ob.obj.id,f))
			return 84;
		//user_object
		user_object const& obj = s_ob.obj;
		// removed: obj.reserved
		if(!p_putc(1,f))
			return 85;
		if(!p_putc(obj.global ? 1 : 0, f))
			return 85;
		//Don't need to save owned_type,owned_i?
		uint32_t datsz = obj.data.size();
		if(!p_iputl(datsz,f))
			return 86;
		for(uint32_t q = 0; q < datsz; ++q)
			if(!p_iputl(obj.data.at(q),f))
				return 87;

		if(!p_iputl(obj.owned_vars,f))
			return 88;

		std::vector<word> types;
		for (auto type : obj.var_types)
			types.push_back((word)type);
		if (!p_putwvec(types, f))
			return 87;

		//scr_func_exec
		scr_func_exec const& exec = obj.destruct;
		if(!p_iputl(exec.pc,f))
			return 89;
		if(!p_iputl(exec.thiskey,f))
			return 90;
		if(!p_iputl((int)exec.type,f))
			return 91;
		if(!p_iputl(exec.i,f))
			return 92;
		if(!p_iputw(exec.script,f))
			return 93;
		if(!p_putwstr(exec.name,f))
			return 94;
		auto& map = s_ob.held_arrays;
		uint32_t arrcount = map.size();
		if(!p_iputl(arrcount,f))
			return 95;
		for(auto it = map.begin(); it != map.end(); ++it)
		{
			auto& pair = *it;
			if(!p_iputl(pair.first,f))
				return 96;
			auto& zsarr = pair.second;
			uint32_t arrsz = zsarr.Size();
			if(!p_iputl(arrsz,f))
				return 97;
			if(!p_iputw((word)zsarr.ObjectType(), f))
				return 97;
			for(uint32_t ind = 0; ind < arrsz; ++ind)
				if(!p_iputl(zsarr[ind],f))
					return 98;
		}
	}
	sz = game.user_portals.size();
	if(!p_iputl(sz,f))
		return 99;
	for(savedportal const& p : game.user_portals)
	{
		if(!p_iputw(p.destdmap, f))
			return 100;
		if(!p_iputw(p.srcdmap, f))
			return 101;
		if(!p_putc(p.srcscr,f))
			return 102;
		if(!p_putc(p.destscr,f))
			return 103;
		if(!p_iputl(p.x, f))
			return 104;
		if(!p_iputl(p.y, f))
			return 105;
		if(!p_iputw(p.sfx,f))
			return 106;
		if(!p_iputl(p.warpfx, f))
			return 107;
		if(!p_iputw(p.spr, f))
			return 108;
	}
	if(!p_putbmap(game.OverrideItems,f))
		return 109;
	if(!p_putbmap(game.screen_data,f))
		return 110;
	if(!p_putbmap(game.xdoors,f))
		return 111;
	if(!p_putc(game.swim_mult,f))
		return 112;
	if(!p_putc(game.swim_div,f))
		return 113;

	if(!p_iputl(game.script_arrays.size(), f))
		return 114;

	for(dword j = 0; j < game.script_arrays.size(); j++)
	{
		auto& array = game.script_arrays[j];
		auto& a = array.arr;

		if(!p_iputl(array.id, f))
			return 115;
		if(!p_putc(array.global ? 1 : 0, f))
			return 85;

		if(!p_putc(array.internal_id.has_value() ? 1 : 0, f))
			return 85;

		//Then we put the size of each container
		if(!p_iputl(a.Size(), f))
			return 116;

		if(!p_iputw((word)a.ObjectType(), f))
			return 117;

		if (a.ObjectType() == script_object_type::untyped)
		{
			std::vector<byte> bytes(array.untyped_array_types.size());
			std::memcpy(bytes.data(), array.untyped_array_types.data(), array.untyped_array_types.size() * sizeof(script_object_type));
			if(!p_putlvec(bytes, f))
				return 119;
		}

		//Followed by its contents
		for(dword k = 0; k < a.Size(); k++)
			if(!p_iputl(a[k], f))
				return 118;
	}

	if(!p_iputl(game.script_objects.size(), f))
		return 114;

	for (auto const& obj : game.script_objects)
	{
		if(!p_iputl(obj.id,f))
			return 84;
		if(!p_putc(obj.global ? 1 : 0, f))
			return 85;

		uint32_t datsz = obj.data.size();
		if(!p_iputl(datsz,f))
			return 86;
		for(uint32_t q = 0; q < datsz; ++q)
			if(!p_iputl(obj.data.at(q),f))
				return 87;

		if(!p_iputl(obj.owned_vars,f))
			return 88;

		std::vector<word> types;
		for (auto type : obj.var_types)
			types.push_back((word)type);
		if (!p_putwvec(types, f))
			return 87;

		//scr_func_exec
		scr_func_exec const& exec = obj.destruct;
		if(!p_iputl(exec.pc,f))
			return 89;
		if(!p_iputl(exec.thiskey,f))
			return 90;
		if(!p_iputl((int)exec.type,f))
			return 91;
		if(!p_iputl(exec.i,f))
			return 92;
		if(!p_iputw(exec.script,f))
			return 93;
		if(!p_putwstr(exec.name,f))
			return 94;
	}

	if(!p_putbmap(game.pos_states,f))
		return 120;
	if(!p_putbmap(game.ffcpos_states,f))
		return 121;

	if(!p_iputl(game.script_stacks.size(), f))
		return 122;

	for (auto const& st : game.script_stacks)
	{
		if(!p_iputl(st.id, f))
			return 123;
		if(!p_putc(st.global ? 1 : 0, f))
			return 124;

		std::vector<int32_t> values(st.theStack.begin(), st.theStack.end());
		if(!p_putlvec(values, f))
			return 125;

		std::vector<byte> types(st.object_types.size());
		for (size_t k = 0; k < st.object_types.size(); k++)
			types[k] = (byte)st.object_types[k];
		if(!p_putlvec(types, f))
			return 127;
	}
	if(!p_putbmap(game.gen_inst_init,f))
		return 128;

	if(!p_iputl(game.engine_object_slots.size(), f))
		return 129;
	for (auto [slot, type] : game.engine_object_slots)
	{
		if(!p_putc((byte)slot.storage, f))
			return 130;
		if(!p_iputl(slot.key, f))
			return 131;
		if(!p_iputl(slot.index, f))
			return 132;
		if(!p_putc((byte)type, f))
			return 133;
	}

	return 0;
}

bool _write_save(save_t* save, std::string& err, std::optional<int> backup_limit)
{
	if (!save->write_to_disk)
		return true;

	if (save->path.empty())
	{
		err = "Cannot save file without path set";
		assert(false);
		return false;
	}

	std::string tmp_filename = util::create_temp_file_path(save->path.string());
	PACKFILE *f = pack_fopen(tmp_filename.c_str(), F_WRITE_PACKED);

	if (!f)
	{
		util::delete_file(tmp_filename);
		err = "Failed to open file";
		return false;
	}

	// Say why the disk refused a write (ex: it is full), when it did.
	auto reason = [](int error) {
		return error ? fmt::format(" ({})", std::generic_category().message(error)) : "";
	};

	*allegro_errno = 0;
	if (int ret = write_save(f, save); ret)
	{
		int write_errno = pack_ferror(f) ? *allegro_errno : 0;
		pack_fclose(f);
		util::delete_file(tmp_filename);
		err = fmt::format("Failed to save file in write_save, code: {}{}", ret, reason(write_errno));
		return false;
	}

	// The last of the file is written when it is closed.
	*allegro_errno = 0;
	if (pack_fclose(f))
	{
		int close_errno = *allegro_errno;
		util::delete_file(tmp_filename);
		err = fmt::format("Failed to finish writing the save file{}", reason(close_errno));
		return false;
	}

	// Move existing save to backup folder.
	backup_save(save->path);

	std::error_code ec;
	fs::rename(tmp_filename.c_str(), save->path, ec);
	if (ec)
	{
		err = fmt::format("Error saving: {}", ec.message());
		return false;
	}

	// Only now that the new save is in place, delete the backups past the limit.
	prune_backups(save->path, backup_limit.value_or(get_backup_limit()));

#ifdef __EMSCRIPTEN__
	em_sync_fs();
#endif

	Z_message("write save: %s\n", save->path.string().c_str());
	return true;
}

// call once at startup
void saves_init()
{
	saves.clear();
	currgame = -1;
	if (game)
		game->Clear();
	else
		game = new gamedata();
}

static bool load_from_save_file(ReadMode read_mode, fs::path filename, std::vector<save_t>& out_saves, std::string& err)
{
	std::string error;
	int32_t ret;
	PACKFILE *pf=NULL;
	char tmpfilename[512];
	temp_name(tmpfilename, sizeof(tmpfilename));

	auto filenameStr = filename.string();
	auto filenameCStr = filenameStr.c_str();

	// decode to temp file
#ifdef __EMSCRIPTEN__
    if (em_is_lazy_file(filenameStr))
    {
        em_fetch_file(filenameStr);
    }
#endif

	if (!util::file_exists(filename))
	{
		error = "file does not exist";
		ret = 1;
		goto cantopen;
	}
	else
	{
		auto unencrypted_result = try_open_maybe_legacy_encoded_file(filenameCStr, SAVE_HEADER, OLD_SAVE_HEADER, "SVGM", nullptr);

		pf = unencrypted_result.decoded_pf;
		if (!pf)
		{
			ret = decode_file_007(filenameCStr, tmpfilename, SAVE_HEADER, ENC_METHOD_MAX-1, false, "");
			if (ret)
				ret = decode_file_007(filenameCStr, tmpfilename, OLD_SAVE_HEADER, ENC_METHOD_MAX-1, false, "");
			if (ret)
			{
				error = "can't decode";
				goto cantopen;
			}
			pf = pack_fopen(tmpfilename, F_READ_PACKED);
		}

		int count;
		int32_t qe_error = qe_OK;
		ret = read_saves(read_mode, pf, out_saves, &count, &qe_error);
		if (ret)
		{
			if (qe_error == qe_version)
				error = "This save was made by a newer version of ZQuest Classic, so this version can't open it.";
			else
				error = fmt::format("failed reading (code {})", ret);
			goto cantopen;
		}

		if (count == 0)
		{
			error = "no save slots";
			ret = -1;
			goto cantopen;
		}

		if (read_mode == ReadMode::Header)
		{
			for (auto& save : out_saves)
			{
				save.header = new gamedata_header(save.game->header);
				delete save.game;
				save.game = nullptr;
			}
		}
		else if (read_mode == ReadMode::Size)
		{
			out_saves.resize(count);
		}
	}

	if (pf)
		pack_fclose(pf);

	return true;

cantopen:
	{
		if (pf)
			pack_fclose(pf);
		out_saves.clear();

		err = fmt::format("Cannot open save file: {}\n{}", filename.string().c_str(), error);
		return false;
	}
}

bool _load_from_save_file_expect_one(ReadMode read_mode, fs::path path, save_t& out_save, std::string& err)
{
	std::vector<save_t> saves;

	if (!load_from_save_file(read_mode, path, saves, err))
		return false;

	if (saves.size() > 1)
	{
		err = "Expected one save in this file, but found many";
		return false;
	}
	if (saves.size() == 0)
	{
		err = "Expected one save in this file, but found none";
		return false;
	}

	auto old_index = out_save.index;
	out_save = std::move(saves[0]);
	out_save.index = old_index;
	out_save.path = path;
	return true;
}

bool saves_is_valid_slot(int index)
{
	return index >= 0 && index < saves.size();
}

template<typename TP>
static std::time_t to_time_t(TP tp) {
    using namespace std::chrono;
    auto sctp = time_point_cast<system_clock::duration>(tp - TP::clock::now() + system_clock::now());
    return system_clock::to_time_t(sctp);
}

static bool get_save(save_t*& out_save, int index, bool full_data, std::string& err)
{
	if (!saves_is_valid_slot(index))
	{
		out_save = nullptr;
		err = "Invalid save slot index";
		return false;
	}

	auto& save = saves[index];
	save.did_error = false;
	save.error_time = 0;

	if (full_data)
	{
		if (save.game)
		{
			out_save = &save;
			return true;
		}
	}
	else
	{
		if (save.header)
		{
			out_save = &save;
			return true;
		}
	}

	if (index >= 0)
	{
		if (!save.game)
		{
			if (!_load_from_save_file_expect_one(full_data ? ReadMode::All : ReadMode::Header, save.path, save, err))
			{
				out_save = nullptr;
				std::error_code ec;
				auto write_time = fs::last_write_time(save.path, ec);
				save.error_time = to_time_t(write_time);
				save.did_error = true;
				return false;
			}
		}
	}

	out_save = &save;
	return true;
}

static bool ensure_loaded(const save_t* save, std::string& err)
{
	save_t* ptr;
	return get_save(ptr, save->index, true, err);
}

static bool maybe_split_save_file(fs::path filename, std::string& err)
{
	if (!util::file_exists(filename))
	{
		err = fmt::format("File does not exist: {}", filename.string());
		return false;
	}

	// A file that can't be read is left as-is, so it shows up as a broken save slot on the
	// title screen. Failing here would stop the program from starting at all.
	std::string load_err;
	std::vector<save_t> saves;
	if (!load_from_save_file(ReadMode::Size, filename, saves, load_err))
	{
		Z_error("%s\n", load_err.c_str());
		return true;
	}

	if (saves.size() <= 1)
		return true;

	// Load for real.
	saves.clear();
	if (!load_from_save_file(ReadMode::All, filename, saves, load_err))
	{
		Z_error("%s\n", load_err.c_str());
		return true;
	}

	bool errored = false;
	for (auto& save : saves)
	{
		if (save.header->quest == 0)
			continue;

		save.path = create_path_for_new_save(save.header);
		if (!_write_save(&save, err)) errored = true;
	}

	if (errored)
		return false;

	if (!move_to_folder(filename, get_backup_folder_path(), err))
		return false;

	return true;
}

static bool split_up_saves(std::string& err)
{
	auto dir = get_save_folder_path();
	std::set<fs::path> paths;
	for (const auto & entry : fs::directory_iterator(dir))
	{
		if (!entry.is_regular_file())
			continue;

		auto path = entry.path();
		if (path.extension() == ".sav")
			paths.insert(path);
	}

	for (auto path : paths)
	{
		if (!maybe_split_save_file(path, err))
			return false;
	}

	return true;
}

static bool move_legacy_save_file(std::string& err)
{
	auto save_file_path = get_legacy_save_file_path();
	auto save_folder_path = get_save_folder_path();
	if (!util::file_exists(save_file_path))
		return true;

	std::error_code ec;
	fs::copy(save_file_path, save_folder_path, ec);
	if (ec)
	{
		err = ec.message();
		return false;
	}

	fs::remove(save_file_path, ec);
	if (ec)
	{
		err = ec.message();
		return false;
	}

	return true;
}

static void do_save_order()
{
	if (standalone_mode)
		return;

	std::ofstream out(get_save_order_path(), std::ios::binary);
	for (auto& save : saves)
	{
		out << fs::proximate(save.path, get_save_folder_path()).string() << "\n";
	}
    out.close();

#ifdef __EMSCRIPTEN__
	em_sync_fs();
#endif
}

// Creates an empty save_t (no header or gamedata, just path) for every file in the
// save folder.
static bool init_from_save_folder()
{
	auto dir = get_save_folder_path();
	for (const auto & entry : fs::directory_iterator(dir))
	{
		if (!entry.is_regular_file())
			continue;

		auto path = entry.path();
		if (path.extension() == ".sav")
		{
			auto& save = saves.emplace_back();
			save.index = saves.size() - 1;
			save.path = path;
		}
	}

	if (standalone_mode)
		return true;

	std::ifstream file(get_save_order_path());
	std::vector<std::string> lines;
	if (file.is_open())
	{
		std::string line;
		while (util::portable_get_line(file, line))
		{
			if (line.empty())
				continue;

			lines.push_back(line);
		}
	}

	if (!lines.empty())
	{
		std::sort(saves.begin(), saves.end(),
			[&] (const save_t& lhs, const save_t& rhs) {
				std::string lhs_str = fs::proximate(lhs.path, dir).string();
				std::string rhs_str = fs::proximate(rhs.path, dir).string();
				auto a = std::distance(lines.begin(), std::find(lines.begin(), lines.end(), lhs_str));
				auto b = std::distance(lines.begin(), std::find(lines.begin(), lines.end(), rhs_str));
				return a < b;
			});
	}
	else if (!saves.empty())
	{
		do_save_order();
	}

	return true;
}

bool saves_load(std::string& err)
{
	FFCore.kb_typing_mode = false;
	FFCore.skip_ending_credits = 0;
	saves.clear();

	std::error_code ec;
	fs::create_directories(get_save_folder_path(), ec);
	if (ec)
	{
		err = ec.message();
		return false;
	}

	if (standalone_mode)
	{
		assert(!standalone_save_path.empty());
		auto path = get_save_folder_path() / standalone_save_path;
		if (fs::exists(path))
		{
			if (auto r = saves_create_slot(path); !r)
			{
				err = r.error();
				return false;
			}
			return true;
		}

		auto standalone_gamedata = new gamedata();
		standalone_gamedata->header.qstpath = standalone_quest.string();
		standalone_gamedata->header.name = util::find_filename(standalone_quest.string().c_str());

		if (auto r = saves_create_slot(standalone_gamedata, path); !r)
		{
			err = r.error();
			return false;
		}

		return true;
	}

	if (!move_legacy_save_file(err))
		return false;

	// First check which save files need to be split up into individual files.
	if (!split_up_saves(err))
		return false;

	// Should still be empty.
	assert(saves.empty());

	// Lastly, just set up the save vector to contain paths.
	// Each header will get loaded as requested from the title screen. gamedata is read only when needed.
	if (!init_from_save_folder())
		return false;

	int index = 0;
	for (auto& save : saves)
		save.index = index++;

	return true;
}

static void update_icon(save_t* save)
{
	flushItemCache();
	int32_t maxringid = getHighestLevelOfFamily(save->game, itype_ring);
	int32_t ring = 0;
	if (valid_item_id(maxringid))
		ring = get_item_data(maxringid).level;
	// There is an icon for no ring (or level 1), level 2, level 3, and level 4 or higher.
	int32_t i = vbound(ring - 1, 0, 3);

	int32_t t = QMisc.icons[i];
		
	if(t<0 || t>=NEWMAXTILES)
	{
		t=0;
	}
	
	int32_t tileind = t ? t : 28;
	
	byte *si = newtilebuf[tileind].data;

	byte temp_tile[128];
	if (newtilebuf[tileind].format==tf4Bit)
	{
		byte *di = temp_tile;
		byte *src = newtilebuf[tileind].data;
		for (int32_t si=0; si<256; si+=2)
		{
			*di = (src[si]&15) + ((src[si+1]&15) << 4);
			++di;
		}
		si = temp_tile;
	}
	
	if(newtilebuf[tileind].format==tf8Bit)
	{
		for(int32_t j=0; j<128; j++)
		{
			save->game->header.icon[j] = 0;
		}
	}
	else
	{
		for(int32_t j=0; j<128; j++)
		{
			save->game->header.icon[j] = *(si++);
		}
	}
	
	if(t)
	{
		si = colordata + CSET(pSprite(i+spICON1))*3;
	}
	else
	{
		if (i)
		{
			si = colordata + CSET(pSprite(i-1+spBLUE))*3;
		}
		else
		{
			si = colordata + CSET(6)*3;
		}
	}
	
	if(newtilebuf[tileind].format==tf8Bit)
	{
		for(int32_t j=0; j<48; j++)
		{
			save->game->header.pal[j] = 0;
		}
	}
	else
	{
		for(int32_t j=0; j<48; j++)
		{
			save->game->header.pal[j] = *(si++);
		}
	}
}

static bool do_save_games(std::string& err)
{
	if (currgame >= 0)
	{
		saves[currgame].game->Copy(*game);
		// The generic scripts' runtime state lives outside gamedata, so copy it into
		// the save being played here. Not when writing saves to disk: that skipped
		// it in replays and test mode, where saves aren't written, and doing it for
		// every save written wiped the state of saves that weren't being played
		// (notably in the save-file split migration, before any game is loaded).
		save_genscript(*saves[currgame].game);
		update_icon(&saves[currgame]);
	}

	if (currgame >= 0 && save_current_replay_games)
	{
		auto dir = get_save_folder_path() / "current_replay";
		fs::create_directories(dir);
		std::string prefix = "zc_frame_" + std::to_string(replay_get_frame());
		saves[currgame].path = util::create_new_file_path(dir, prefix, ".sav");
		saves[currgame].write_to_disk = true;
		if (!_write_save(&saves[currgame], err))
			return false;
	}

	if (disable_save_to_disk)
	{
		return true;
	}

	fs::create_directories(get_save_folder_path());

	for (auto& save : saves)
	{
		if (!save.header || !save.game)
			continue;

		if (!_write_save(&save, err))
			return false;
	}

	do_save_order();
	return true;
}

bool saves_write()
{
	replay_on_game_saved();
	Saving = true;
	if (!is_headless())
		render_zc();

	std::string err;
	bool success = do_save_games(err);
	Saving = false;

	if (!success)
	{
		Z_error("Error writing saves: %s\n", err.c_str());
		enter_sys_pal();
		InfoDialog("Error writing saves", fmt::format("Error: {}", err)).show();
		exit_sys_pal();
	}

	return success;
}

static void unload_all_but(int index)
{
	// Unload any inactive games.
	for (int i = 0; i < saves.size(); i++)
	{
		if (i != index)
		{
			auto& save = saves[i];
			if (save.game)
			{
				save.header = new gamedata_header(save.game->header);
				delete save.game;
				save.game = nullptr;
			}
		}
	}
}

std::expected<bool, std::string> saves_select(save_t* save)
{
	CHECK(save);

	std::string err;
	if (!ensure_loaded(save, err))
		return std::unexpected(err);

	currgame = save->index;
	game->Copy(*save->game);
	unload_all_but(currgame);
	return true;
}

std::expected<save_t*, std::string> saves_select(int32_t index)
{
	save_t* save;
	if (auto r = saves_get_slot(index, true); !r)
		return std::unexpected(r.error());
	else
		save = r.value();

	currgame = save->index;
	game->Copy(*save->game);
	unload_all_but(currgame);

	return save;
}

void saves_unselect()
{
	if (currgame == -1)
		return;

	auto& save = saves[currgame];
	if (save.game)
	{
		save.header = new gamedata_header(save.game->header);
		delete save.game;
		save.game = nullptr;
	}
	currgame = -1;
	game->Clear();
	unload_all_but(-1);
}

void saves_unload(int32_t index)
{
	if (index == -1)
		return;

	auto& save = saves[index];
	save.unload();

	if (currgame == index)
		currgame = -1;
}

int32_t saves_count()
{
	return saves.size();
}

int32_t saves_current_selection()
{
	return currgame;
}

std::string saves_current_path()
{
	if (currgame == -1)
		return "";

	return saves[currgame].path.string();
}

int saves_find_index(std::string path)
{
	for (int i = 0; i < saves.size(); i++)
	{
		auto& save = saves[i];
		if (save.path == path)
			return i;
	}

	return -1;
}

bool saves_is_slot_loaded(int32_t index, bool full_data)
{
	if (saves.size() <= index)
		return false;
	if (full_data && saves[index].game == nullptr)
		return false;
	return saves[index].header != nullptr;
}

bool saves_has_error(int32_t index)
{
	if (saves.size() <= index)
		return true;

	auto& save = saves[index];
	if (save.did_error)
	{
		if (save.error_time && fs::exists(save.path))
		{
			std::error_code ec;
			auto write_time = fs::last_write_time(save.path, ec);
			time_t tt = to_time_t(write_time);
			return tt == save.error_time;
		}

		return true;
	}

	return false;
}

std::expected<save_t*, std::string> saves_get_slot(int32_t index, bool full_data)
{
	save_t* save;

	std::string err;
	if (!get_save(save, index, full_data, err))
		return std::unexpected(err);

	return save;
}

bool saves_delete(int32_t index, std::string& err)
{
	CHECK(index >= 0 && index < saves.size());
	auto& save = saves[index];

	if (!move_to_folder(save.path, get_deleted_folder_path(), err))
		return false;

	saves.erase(saves.begin() + index);
	do_save_order();

	index = 0;
	for (auto& save : saves)
		save.index = index++;

	return true;
}

bool saves_copy(int32_t from_index, std::string& err)
{
	auto& new_save = saves.emplace_back();
	new_save.index = saves.size() - 1;

	save_t* from_save_mut;
	if (!get_save(from_save_mut, from_index, true, err))
	{
		saves.pop_back();
		return false;
	}

	const save_t* from_save = from_save_mut;
	new_save.path = create_path_for_new_save(from_save->header);
	std::error_code ec;
	bool success = fs::copy_file(from_save->path, new_save.path, ec);
	if (!success)
	{
		saves.pop_back();
		err = ec.message();
		return false;
	}

	new_save.header = new gamedata_header(*from_save->header);

	if (!from_save->header->replay_file.empty())
	{
		if (fs::exists(from_save->header->replay_file))
		{
			new_save.header->replay_file = create_replay_path_for_save(*new_save.header);
			fs::copy(from_save->header->replay_file, new_save.header->replay_file, ec);
			if (ec)
			{
				err = ec.message();
				return false;
			}

			// Need a new UUID - let's just delete it here and a new one when will be generated when
			// the copy is played for the first time.
			replay_continue(new_save.header->replay_file);
			if (replay_has_meta("uuid"))
			{
				replay_set_meta("parent_uuid", replay_get_meta_str("uuid"));
				replay_delete_meta("uuid");
				replay_save();
				replay_quit();
			}
		}
		else
		{
			Z_error("Error copying replay file - %s not found", from_save->header->replay_file.c_str());
			new_save.header->replay_file = "";
		}
	}

	do_save_order();
	return true;
}

std::expected<save_t*, std::string> saves_create_slot(gamedata* game, fs::path path, bool write_to_disk)
{
	auto& save = saves.emplace_back();
	save.index = saves.size() - 1;
	save.game = game;
	save.header = &game->header;
	save.path = path;
	save.write_to_disk = write_to_disk;

	std::string err;
	if (!initialize_new_save(&save, err))
	{
		saves.pop_back();
		return std::unexpected(err);
	}

	return &save;
}

std::expected<save_t*, std::string> saves_create_slot(fs::path path, bool write_to_disk)
{
	if (!fs::exists(path))
		return std::unexpected(fmt::format("file not found: {}", path.string()));

	auto& save = saves.emplace_back();
	save.index = saves.size() - 1;
	save.path = path;
	save.write_to_disk = write_to_disk;

	return &save;
}

std::expected<bool, std::string> saves_update_slot(save_t* save, std::string qstpath)
{
	if (save->header->has_played)
		return std::unexpected("cannot modify quest path for save file that has been played");

	gamedata* new_game = new gamedata();
	new_game->header.qstpath = qstpath;
	new_game->header.name = save->header->name;
	new_game->set_maxlife(3*16);
	new_game->set_life(3*16);
	new_game->set_maxbombs(8);
	new_game->set_continue_dmap(0);
	new_game->set_continue_scrn(0xFF);

	delete save->header;
	save->header = &new_game->header;
	save->game = new_game;

	if (save->write_to_disk && !save->path.empty() && fs::exists(save->path))
	{
		std::error_code ec;
		fs::remove(save->path, ec);
		if (ec)
			return std::unexpected(ec.message());

		save->path = "";
	}

	std::string err;
	if (!initialize_new_save(save, err))
	{
		saves.pop_back();
		return std::unexpected(err);
	}

	return true;
}

save_t* saves_create_test_slot(gamedata* game, fs::path path)
{
	auto& save = saves.emplace_back();
	save.index = saves.size() - 1;
	save.path = path;
	save.write_to_disk = false;
	if (game)
	{
		save.game = game;
		save.header = &game->header;
	}

	return &save;
}

static bool initialize_new_save(save_t* save, std::string& err)
{
	CHECK(save);
	CHECK(!save->header->has_played);

	if (!ensure_loaded(save, err))
		return false;

	int ret = load_quest(save->game);
	if (ret)
	{
		if (ret != qe_cancel)
			err = fmt::format("load_quest error code: {} ({})", qst_error[ret], ret);
		return false;
	}

	if (save->write_to_disk)
	{
		if (!save->path.empty() && fs::exists(save->path))
		{
			err = fmt::format("Save file already exists, can't make a new save slot: {}", save->path.string());
			return false;
		}

		if (save->path.empty())
			save->path = create_path_for_new_save(save->header);
	}

	// write_save stores the portable form; also keep the in-memory header
	// consistent with what will land on disk.
	save->game->header.qstpath = portable_qstpath(save->game->header.qstpath);

	save->game->set_maxlife(zinit.mcounter[crLIFE]);
	save->game->set_life(zinit.mcounter[crLIFE]);
	save->game->set_hp_per_heart(zinit.hp_per_heart);
	save->game->header.life = save->game->get_life();
	save->game->header.maxlife = save->game->get_maxlife();
	save->game->header.hp_per_heart_container = save->game->get_hp_per_heart();

	if (standalone_mode)
	{
		// Why does the continue screen need set when
		// everything else gets set automatically?
		save->game->set_continue_dmap(0);
		save->game->set_continue_scrn(0xFF);
		save->game->set_hasplayed(false);
	}

	update_icon(save);

	unload_all_but(save->index);
	if (save->write_to_disk)
	{
		if (!do_save_games(err))
			return false;
	}

	return true;
}

void saves_enable_save_current_replay()
{
	save_current_replay_games = true;
}

