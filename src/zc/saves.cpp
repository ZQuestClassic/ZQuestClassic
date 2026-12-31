#include "zc/saves.h"

#include "allegro/file.h"
#include "base/expected.h"
#include "base/general.h"
#include "base/packfile.h"
#include "base/misctypes.h"
#include "base/dmap.h"
#include "qst.h"
#include "base/util.h"
#include "base/win_encoding.h"
#include "base/zapp.h"
#include "base/zdefs.h"
#include "base/zsys.h"
#include "dialog/info.h"
#include "zc/zelda.h"
#include "zc/ffscript.h"
#include "zc/replay.h"
#include "pal.h"
#include "tiles.h"
#include "items.h"
#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <system_error>
#include <vector>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <fmt/format.h>
#include <fmt/ranges.h>

#ifndef _WIN32
#include <csignal>
#include <sys/resource.h>
#endif

namespace fs = std::filesystem;

#ifdef __EMSCRIPTEN__
#include "base/emscripten_utils.h"
#endif

extern FFScript FFCore;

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

	auto dest = create_new_file_path(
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
		title = get_filename(header->qstpath.c_str());

	std::string filename_prefix = fmt::format("{}-{}-{}", timestamp, title, header->name);
	sanitize(filename_prefix);
	return create_new_file_path(get_save_folder_path(), filename_prefix, ".sav").string();
}

enum class ReadMode
{
	All,
	Header,
	Size,
};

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
	word section_cversion=0;
	dword section_size = 0;
	
	//section id
	if(!p_mgetl(&section_id,f))
	{
		return 1;
	}
	
	//section version info
	if(!p_igetw(&section_version,f))
	{
		return 2;
	}

	if (section_version > V_SAVEGAME)
	{
		if (out_qe_error)
			*out_qe_error = qe_version;
		return 2;
	}
	
	if(!p_igetw(&section_cversion,f))
	{
		return 3;
	}
	
	if(section_version < 11) //Sorry!
	{
		//Currently unsupported
		return 1;
	}
	
	//section size
	if(!p_igetl(&section_size,f))
	{
		return 4;
	}
	
	if(!p_igetw(&count,f))
	{
		return 5;
	}

	if (out_count)
		*out_count = count;
	if (read_mode == ReadMode::Size)
		return 0;

	for (int32_t i = 0; i < count; i++)
	{
		auto& save = out_saves.emplace_back();
		save.index = out_saves.size() - 1;
		save.game = new gamedata();
		save.game->header.sversion = section_version;
		save.header = &save.game->header;
		gamedata& game = *save.game;

		if(!p_getstr(name,9,f))
		{
			return 6;
		}
		
		game.set_name(name);
		
		if(!p_getc(&tempbyte,f))
		{
			return 7;
		}
		
		game.set_quest(tempbyte);
		
		if(section_version<3)
		{
			if(!p_igetw(&tempword,f))
			{
				return 8;
			}
			
			game.set_counter(tempword, 0);
			game.set_dcounter(tempword, 0);
			
			if(!p_igetw(&tempword,f))
			{
				return 9;
			}
			
			game.set_maxcounter(tempword, 0);
			
			if(!p_igetw(&tempshort,f))
			{
				return 10;
			}
			
			game.set_dcounter(tempshort, 1);
			
			if(!p_igetw(&tempword,f))
			{
				return 11;
			}
			
			game.set_counter(tempword, 1);
			
			if(!p_igetw(&tempword,f))
			{
				return 12;
			}
			
			game.set_counter(tempword, 3);
			game.set_dcounter(tempword, 3);
		}
		
		if(!p_igetw(&tempword,f))
		{
			return 13;
		}
		
		game.set_deaths(tempword);
		
		if(section_version<3)
		{
			if(!p_getc(&tempbyte,f))
			{
				return 14;
			}
			
			game.set_counter(tempbyte, 5);
			game.set_dcounter(tempbyte, 5);
			
			if(!p_getc(&tempbyte,f))
			{
				return 15;
			}
			
			game.set_maxcounter(tempbyte, 2);
		}
		
		if(section_version<4)
		{
			if(!p_getc(&tempbyte,f))
			{
				return 16;
			}
			
			game.set_wlevel(tempbyte);
		}
		
		if(!p_getc(&tempbyte,f))
		{
			return 17;
		}
		
		if (section_version < 24) tempbyte = (tempbyte ? DIDCHEAT_BIT : 0);
		game._cheat = tempbyte;
		
		char temp;
		
		for(int32_t j=0; j<MAXITEMS; j++)
		{
			if(!p_getc(&temp, f))
				return 18;
				
			game.set_item_no_flush(j, (temp != 0));
		}
		
		size_t versz = section_version<31 ? 9 : 16;
		if(!p_getstr(game.version,versz,f))
		{
			return 20;
		}

		if (!p_getstr(&game.header.title,65,f))
		{
			return 21;
		}
		
		if(!p_getc(&tempbyte,f))
		{
			return 22;
		}
		
		game.set_hasplayed(tempbyte);
		
		if(!p_igetl(&tempdword,f))
		{
			return 23;
		}
		
		game.set_time(tempdword);
		
		if(!p_getc(&tempbyte,f))
		{
			return 24;
		}
		
		game.set_timevalid(tempbyte);
		
		if(section_version >= 37)
		{
			if(!p_getbvec(&game.lvlitems,f))
				return 25;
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
			{
				return 26;
			}
			
			game.set_HCpieces(tempbyte);
		}
		
		if(!p_getc(&tempbyte,f))
		{
			return 27;
		}
		
		game.set_continue_scrn(tempbyte);
		
		if(section_version <= 5)
		{
			if(!p_getc(&tempbyte,f))
			{
				return 28;
			}
			
			game.set_continue_dmap(tempbyte);
		}
		else
		{
			if(!p_igetw(&tempword,f))
			{
				return 28;
			}
			
			game.set_continue_dmap(tempword);
		}
		
		if(section_version<3)
		{
			if(!p_igetw(&tempword,f))
			{
				return 29;
			}
			
			game.set_counter(tempword, 4);
			
			if(!p_igetw(&tempword,f))
			{
				return 30;
			}
			
			game.set_maxcounter(tempword, 4);
			
			if(!p_igetw(&tempshort,f))
			{
				return 31;
			}
			
			game.set_dcounter(tempshort, 4);
		}
		
		if(section_version<4)
		{
			if(!p_getc(&tempbyte,f))
			{
				return 32;
			}
			
			game.set_magicdrainrate(tempbyte);
			
			if(!p_getc(&tempbyte,f))
			{
				return 33;
			}
			
			game.set_canslash(tempbyte);
		}
		
		if(section_version <= 5)
		{
			for(int32_t j=0; j<OLDMAXDMAPS; ++j)
			{
				if(!p_getc(&(game.visited[j]),f))
				{
					return 34;
				}
			}
			
			for(int32_t j=0; j<OLDMAXDMAPS*64; ++j)
			{
				byte tempBMaps[OLDMAXDMAPS*64] = {0};
				for(int32_t j=0; j<OLDMAXDMAPS*64; ++j)
				{
					if(!p_getc(&(tempBMaps[j]),f))
					{
						return 35;
					}
				}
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
			{
				if(!p_getc(&(game.visited[j]),f))
				{
					return 34;
				}
			}
			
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
			for(int32_t j=0; j<MAXSCRSNORMAL; j++)
				if(!p_igetw(&game.maps[j],f))
					return 36;
			for(int32_t j=0; j<MAXSCRSNORMAL; ++j)
				if(!p_getc(&(game.guys[j]),f))
					return 37;
		}
		else
		{
			if(!p_getbvec(&game.bmaps, f))
				return 35;
			if(!p_getbvec(&game.maps, f))
				return 36;
			if(!p_getbvec(&game.guys, f))
				return 37;
		}
		

		if (!p_getwstr(&game.header.qstpath, f))
			return 38;

		// Convert path separators so save files work across platforms (hopefully)
		regulate_path(game.header.qstpath);
		util::legacy_path_to_utf8(game.header.qstpath);
		
		if(!pfread(game.header.icon,sizeof(game.header.icon),f))
		{
			return 40;
		}
		
		if(!pfread(game.header.pal,sizeof(game.header.pal),f))
		{
			return 41;
		}
		for(int32_t j=0; j<48; j++)
			game.header.pal[j]&=63;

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
			if ( section_version >= 12 && FFCore.getQuestHeaderInfo(vZelda) >= 0x253 || section_version >= 16)
			/* 2.53.1 also have a v12 for this section. 
			I needed to path this to ensure that the s_v is specific to the build.
			I also skipped 13 to 15 so that 2.53.1 an use these if needed with the current patch. -Z
			*/
			{
				for(int32_t j=0; j<MAX_SCRIPT_REGISTERS; j++)
				{
				if(!p_igetl(&game.global_d[j],f))
				{
					return 45;
				}
				}
			}
			else
			{
				for(int32_t j=0; j<256; j++)
				{
					if(!p_igetl(&game.global_d[j],f))
					{
						return 45;
					}
				}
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
				{
					return 46;
				}
				
				game.set_counter(tempword, j);
				
				if(!p_igetw(&tempword,f))
				{
					return 47;
				}
				
				game.set_maxcounter(tempword, j);
				
				if(!p_igetw(&tempshort,f))
				{
					return 48;
				}
				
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
				{
					return 49;
				}
				
				game.set_generic(templong, j);
			}
		}
		else if(section_version>3)
		{
			for(int32_t j=0; j<256; j++)
			{
				if(!p_getc(&tempbyte,f))
				{
					return 49;
				}
				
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
			if(tempdword > 214748)
				return 53;
			game.globalRAM.resize(tempdword);
			
			for(dword j = 0; j < game.globalRAM.size(); j++)
			{
				ZScriptArray& a = game.globalRAM[j];
				
				//We get the size of each container
				if(!p_igetl(&tempdword, f))
					return 54;
					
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
		if((section_version > 11 && FFCore.getQuestHeaderInfo(vZelda) < 0x255) || (section_version > 15 && FFCore.getQuestHeaderInfo(vZelda) >= 0x255))
		{
			if(!p_igetw(&tempword2, f))
			{
				return 56;
			}
			
			game.forced_awpn = tempword2;
			
			if(!p_igetw(&tempword3, f))
			{
				return 57;
			}
			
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
		
		if(section_version >= 21)
		{
			for(int32_t j=0; j<MAXITEMS; ++j)
			{
				if(!p_getc(&(game.item_messages_played[j]),f))
				{
					return 63;
				}
			}
		}
		else 
		{
			std::fill(game.item_messages_played, game.item_messages_played+MAXITEMS, 0);
		}
		if(section_version >= 22)
		{
			for(int32_t j=0; j<256; ++j)
			{
				if(!p_getc(&(game.bottleSlots[j]),f))
				{
					return 64;
				}
			}
		}
		else 
		{
			memset(game.bottleSlots, 0, sizeof(game.bottleSlots));
		}
		if(section_version >= 23)
		{
			if(!p_igetw(&(game.saved_mirror_portal.destdmap), f))
			{
				return 65;
			}
			if(!p_igetw(&(game.saved_mirror_portal.srcdmap), f))
			{
				return 66;
			}
			if(!p_getc(&(game.saved_mirror_portal.srcscr),f))
			{
				return 67;
			}
			if(section_version >= 32)
			{
				if(!p_getc(&(game.saved_mirror_portal.destscr),f))
				{
					return 67;
				}
			}
			else game.saved_mirror_portal.destscr = game.saved_mirror_portal.srcscr;
			if(!p_igetl(&(game.saved_mirror_portal.x), f))
			{
				return 68;
			}
			if(!p_igetl(&(game.saved_mirror_portal.y), f))
			{
				return 69;
			}
			if(!p_getc(&(game.saved_mirror_portal.sfx),f))
			{
				return 70;
			}
			if(!p_igetl(&(game.saved_mirror_portal.warpfx), f))
			{
				return 71;
			}
			if(!p_igetw(&(game.saved_mirror_portal.spr), f))
			{
				return 72;
			}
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
				if(!p_igetl(&(game.xstates[j]),f))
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
				saved_user_object& s_ob = game.user_objects.emplace_back();
				if(!p_igetl(&s_ob.object_index,f))
					return 84;
				// The object is copied into this slot when the game starts.
				if(unsigned(s_ob.object_index) >= MAX_USER_OBJECTS)
					return 84;
				//user_object
				user_object& obj = s_ob.obj;
				if(!p_getc(&tempbyte,f))
					return 85;
				obj.reserved = tempbyte!=0;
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
					ZScriptArray zsarr;
					if(arrsz > MAX_SAVED_ARRAY_SIZE)
						return 97;
					zsarr.Resize(arrsz);
					zsarr.setValid(true); //should always be valid
					for(uint32_t q = 0; q < arrsz; ++q)
					{
						if(!p_igetl(&templong,f))
							return 98;
						zsarr[q] = templong;
					}
					map[arr_index] = zsarr;
				}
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
				if(!p_getc(&(p.sfx),f))
					return 106;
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
	int32_t section_cversion=CV_SAVEGAME;
	int32_t section_size=0;
	game.normalize();
	
	//section id
	if(!p_mputl(section_id,f))
		return 1;
	
	//section version info
	if(!p_iputw(section_version,f))
		return 2;
	
	if(!p_iputw(section_cversion,f))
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
	
	for(int32_t j=0; j<MAXITEMS; j++)
		if(!p_putc(game.get_item(j) ? 1 : 0,f))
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
	
	if(!pfwrite(game.header.icon,sizeof(game.header.icon),f))
		return 40;
	
	if(!pfwrite(game.header.pal,sizeof(game.header.pal),f))
		return 41;
	
	if(!p_putbvec(game.lvlkeys,f))
		return 42;
	
	if(!p_putbmap(game.screen_d,f))
		return 43;
	
	for(int32_t j=0; j<MAX_SCRIPT_REGISTERS; j++)
		if(!p_iputl(game.global_d[j],f))
			return 44;
	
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
	
	//First we put the size of the vector
	if(!p_iputl(game.globalRAM.size(), f))
		return 51;
		
	for(dword j = 0; j < game.globalRAM.size(); j++)
	{
		ZScriptArray& a = game.globalRAM[j];
		
		//Then we put the size of each container
		if(!p_iputl(a.Size(), f))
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
	if(!pfwrite(game.item_messages_played,MAXITEMS*sizeof(bool),f))
		return 61;
	if(!pfwrite(game.bottleSlots,256*sizeof(byte),f))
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
	if(!p_putc(game.saved_mirror_portal.sfx,f))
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
	uint32_t sz = game.user_objects.size();
	if(!p_iputl(sz,f))
		return 83;
	for(saved_user_object const& s_ob : game.user_objects)
	{
		if(!p_iputl(s_ob.object_index,f))
			return 84;
		//user_object
		user_object const& obj = s_ob.obj;
		if(!p_putc(obj.reserved?1:0,f))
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
		if(!p_putc(p.sfx,f))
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
	return 0;
}

// backup_limit: how many old copies of the save to keep, instead of the config's.
static bool write_save(save_t* save, std::string& err, std::optional<int> backup_limit = std::nullopt)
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
		delete_file(tmp_filename.c_str());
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
		delete_file(tmp_filename.c_str());
		err = fmt::format("Failed to save file in write_save, code: {}{}", ret, reason(write_errno));
		return false;
	}

	// The last of the file is written when it is closed.
	*allegro_errno = 0;
	if (pack_fclose(f))
	{
		int close_errno = *allegro_errno;
		delete_file(tmp_filename.c_str());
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
	game = new gamedata();
}

static bool load_from_save_file(ReadMode read_mode, fs::path filename, std::vector<save_t>& out_saves, std::string& err)
{
	std::string error;
	int32_t ret;
	PACKFILE *pf=NULL;
	char tmpfilename[L_tmpnam];
	temp_name(tmpfilename);

	auto filenameStr = filename.string();
	auto filenameCStr = filenameStr.c_str();

	// decode to temp file
#ifdef __EMSCRIPTEN__
    if (em_is_lazy_file(filenameStr))
    {
        em_fetch_file(filenameStr);
    }
#endif

	if (!exists(filename))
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
				error = "failed reading";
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

static bool load_from_save_file_expect_one(ReadMode read_mode, fs::path path, save_t& out_save, std::string& err)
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

#ifdef ZC_FUZZ
void saves_fuzz_load(fs::path path)
{
	save_t save;
	std::string err;
	load_from_save_file_expect_one(ReadMode::All, path, save, err);
}
#endif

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
			if (!load_from_save_file_expect_one(full_data ? ReadMode::All : ReadMode::Header, save.path, save, err))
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
	if (!exists(filename))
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
		if (!write_save(&save, err)) errored = true;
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
	if (!exists(save_file_path))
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
static bool init_from_save_folder(std::string& err)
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
		standalone_gamedata->header.name = get_filename(standalone_quest.string().c_str());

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
	if (!init_from_save_folder(err))
		return false;

	int index = 0;
	for (auto& save : saves)
		save.index = index++;

	return true;
}

static void update_icon(save_t* save)
{
	flushItemCache();
	int32_t maxringid = getHighestLevelOfFamily(save->game, itemsbuf, itype_ring);
	int32_t ring = 0;
	if (maxringid != -1)
	{
		ring = itemsbuf[maxringid].fam_type;
	}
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
	// Not sure why this happens, but apparently it does...
	for (const auto& save : saves)
	{
		if (!save.header) continue;

		for(int32_t j=0; j<48; j++)
		{
			save.header->pal[j]&=63;
		}
	}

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
		saves[currgame].path = create_new_file_path(dir, "zc", ".sav", true);
		saves[currgame].write_to_disk = true;
		if (!write_save(&saves[currgame], err))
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

		if (!write_save(&save, err))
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

expected<bool, std::string> saves_select(save_t* save)
{
	assert(save);

	std::string err;
	if (!ensure_loaded(save, err))
		return make_unexpected(err);

	currgame = save->index;
	game->Copy(*save->game);
	unload_all_but(currgame);
	return true;
}

expected<save_t*, std::string> saves_select(int32_t index)
{
	save_t* save;
	if (auto r = saves_get_slot(index, true); !r)
		return make_unexpected(r.error());
	else
		save = r.value();

	if (save->header->sversion > V_SAVEGAME)
		return make_unexpected(fmt::format("This save was last saved in a newer version of ZC (save format version: {}).", save->header->sversion));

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

expected<save_t*, std::string> saves_get_slot(int32_t index, bool full_data)
{
	save_t* save;

	std::string err;
	if (!get_save(save, index, full_data, err))
		return make_unexpected(err);

	return save;
}

bool saves_delete(int32_t index, std::string& err)
{
	assert(index >= 0 && index < saves.size());
	auto& save = saves[index];

	if (!move_to_folder(save.path, get_deleted_folder_path(), err))
		return false;

	saves.erase(saves.begin() + index);
	do_save_order();

	index = 0;
	for (auto& save : saves)
		save.index = index++;

	if(listpos>saves_count()-1)
		listpos=zc_max(listpos-3,0);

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

expected<save_t*, std::string> saves_create_slot(gamedata* game, fs::path path, bool write_to_disk)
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
		return make_unexpected(err);
	}

	return &save;
}

expected<save_t*, std::string> saves_create_slot(fs::path path, bool write_to_disk)
{
	if (!fs::exists(path))
		return make_unexpected(fmt::format("file not found: {}", path.string()));

	auto& save = saves.emplace_back();
	save.index = saves.size() - 1;
	save.path = path;
	save.write_to_disk = write_to_disk;

	return &save;
}

expected<bool, std::string> saves_update_slot(save_t* save, std::string qstpath)
{
	if (save->header->has_played)
		return make_unexpected("cannot modify quest path for save file that has been played");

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
			return make_unexpected(ec.message());

		save->path = "";
	}

	std::string err;
	if (!initialize_new_save(save, err))
	{
		saves.pop_back();
		return make_unexpected(err);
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
	assert(save);
	assert(!save->header->has_played);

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

template<std::size_t N, class T>
constexpr std::size_t countof(T(&)[N]) { return N; }

template <typename T>
static bool gd_compare(T a, T b)
{
	return a == b;
}

static bool gd_compare(const char* a, const char* b)
{
	return strcmp(a, b) == 0;
}

bool saves_test()
{
	// For some reason MSVC hangs on compiling gamedata==
#ifndef _WIN32
	// First make sure there are not accidentally equalities that are impossible,
	// like fields that have pointers to objects.
	gamedata* g1 = new gamedata();
	gamedata* g2 = new gamedata();
	g1->saved_mirror_portal.clearUID();
	g2->saved_mirror_portal.clearUID();
	if (*g1 != *g2)
	{
		delete g1;
		delete g2;
		printf("failed: g1 == g2\n");
		return false;
	}
	delete g1;
	delete g2;
#endif

	gamedata* game = new gamedata();
	game->header.sversion = V_SAVEGAME;
	game->header.qstpath = "somegame.qst";
	game->header.title = "I am a test";
	game->header.name = "test";
	game->header.deaths = 10;
	game->header.has_played = true;
	game->header.life = game->get_life();
	game->header.maxlife = game->get_maxlife();
	game->header.hp_per_heart_container = game->get_hp_per_heart();
	game->OverrideItems[0] = 0;
	game->OverrideItems[511] = 511;
	// Checked below: writing a save must keep its stored generic script state, rather
	// than replace it with the state of the scripts that are running (none, here).
	game->gen_doscript.set(1, true);
	game->gen_exitState[1] = 2;
	game->gen_reloadState[1] = 3;
	game->gen_initd[1][0] = 40000;
	game->gen_eventstate[1] = 5;
	game->gen_data[1].resize(2);
	game->gen_data[1][1] = 60000;
	// Does not persist.
	// game->header.did_cheat = true;

	save_t save;
	save.game = game;
	save.header = &game->header;
	save.path = "test.sav";
	save.write_to_disk = true;

	std::string err;
	if (!write_save(&save, err))
	{
		printf("failed write_save: %s\n", err.c_str());
		return false;
	}

	save.game = nullptr;
	save.header = nullptr;

	if (!load_from_save_file_expect_one(ReadMode::All, save.path, save, err))
	{
		printf("failed load_from_save_file_expect_one: %s\n", err.c_str());
		return false;
	}

	// Not compared against `game`, which a write that takes the running scripts' state
	// would have changed too.
	if (!save.game->gen_doscript.get(1) || save.game->gen_exitState[1] != 2 || save.game->gen_reloadState[1] != 3
		|| save.game->gen_initd[1][0] != 40000 || save.game->gen_eventstate[1] != 5
		|| save.game->gen_data[1].size() != 2 || save.game->gen_data[1][1] != 60000)
	{
		printf("generic script state was not kept by write_save\n");
		return false;
	}

	#define SAVE_TEST_FIELD(field) if (!gd_compare(game->field, save.game->field)) {\
		printf("game->%s != save.game->%s\n", #field, #field);\
		printf("%s\n", fmt::format("{} != {}", game->field, save.game->field).c_str());\
		return false;\
	}

	#define SAVE_TEST_FIELD_NOFMT(field) if (!gd_compare(game->field, save.game->field)) {\
		printf("game->%s != save.game->%s\n", #field, #field);\
		return false;\
	}

	#define SAVE_TEST_VECTOR(field) for (int i = 0; i < game->field.size(); i++) {\
		if (!gd_compare(game->field[i], save.game->field[i])) {\
			printf("game->%s[%d] != save.game->%s[%d]\n", #field, i, #field, i);\
			printf("%s\n", fmt::format("{} != {}", game->field[i], save.game->field[i]).c_str());\
			return false;\
		}\
	}

	#define SAVE_TEST_VECTOR_NOFMT(field) for (int i = 0; i < game->field.size(); i++) {\
		if (!gd_compare(game->field[i], save.game->field[i])) {\
			printf("game->%s[%d] != save.game->%s[%d]\n", #field, i, #field, i);\
			return false;\
		}\
	}
	
	#define SAVE_TEST_VECTOR_2D(field) for (int i = 0; i < game->field.size(); ++i) {\
		for(int j = 0; j < game->field[i].size(); ++j) {\
			if (!gd_compare(game->field[i][j], save.game->field[i][j])) {\
				printf("game->%s[%d][%d] != save.game->%s[%d][%d]\n", #field, i, j, #field, i, j);\
				printf("%s\n", fmt::format("{} != {}", game->field[i][j], save.game->field[i][j]).c_str());\
				return false;\
			}\
		}\
	}
	
	#define SAVE_TEST_BITSTRING(field) \
		SAVE_TEST_VECTOR(field.inner())

	#define SAVE_TEST_ARRAY(field) for (int i = 0; i < countof(game->field); i++) {\
		if (!gd_compare(game->field[i], save.game->field[i])) {\
			printf("game->%s[%d] != save.game->%s[%d]\n", #field, i, #field, i);\
			printf("%s\n", fmt::format("{} != {}", game->field[i], save.game->field[i]).c_str());\
			return false;\
		}\
	}

	#define SAVE_TEST_ARRAY_NOFMT(field) for (int i = 0; i < countof(game->field); i++) {\
		if (!gd_compare(game->field[i], save.game->field[i])) {\
			printf("game->%s[%d] != save.game->%s[%d]\n", #field, i, #field, i);\
			return false;\
		}\
	}

	#define SAVE_TEST_ARRAY_2D(field) for (int i = 0; i < countof(game->field); i++) {\
		for (int j = 0; j < countof(game->field[0]); j++) {\
			if (!gd_compare(game->field[i][j], save.game->field[i][j])) {\
				printf("game->%s[%d][%d] != save.game->%s[%d][%d]\n", #field, i, j, #field, i, j);\
				printf("%s\n", fmt::format("{} != {}", game->field[i][j], save.game->field[i][j]).c_str());\
				return false;\
			}\
		}\
	}

	#define SAVE_TEST_ARRAY_2D_NOFMT(field) for (int i = 0; i < countof(game->field); i++) {\
		for (int j = 0; j < countof(game->field[0]); j++) {\
			if (!gd_compare(game->field[i][j], save.game->field[i][j])) {\
				printf("game->%s[%d][%d] != save.game->%s[%d][%d]\n", #field, i, j, #field, i, j);\
				return false;\
			}\
		}\
	}

	// Test some (but not all ... I got lazy) of the fields, in the order found in the save format.
	SAVE_TEST_FIELD(get_name());
	SAVE_TEST_FIELD(get_quest());
	SAVE_TEST_FIELD(get_deaths());
	SAVE_TEST_FIELD(_cheat);
	SAVE_TEST_ARRAY(item);
	SAVE_TEST_ARRAY(version);
	SAVE_TEST_FIELD(get_hasplayed());
	SAVE_TEST_FIELD(get_time());
	SAVE_TEST_FIELD(get_timevalid());
	SAVE_TEST_VECTOR(lvlitems);
	SAVE_TEST_FIELD(get_continue_scrn());
	SAVE_TEST_FIELD(get_continue_dmap());
	SAVE_TEST_ARRAY(visited);
	SAVE_TEST_VECTOR(bmaps);
	SAVE_TEST_VECTOR(maps);
	SAVE_TEST_VECTOR(guys);
	SAVE_TEST_VECTOR(lvlkeys);
	SAVE_TEST_VECTOR_2D(screen_d);
	SAVE_TEST_ARRAY(global_d);
	SAVE_TEST_ARRAY(_counter);
	SAVE_TEST_ARRAY(_maxcounter);
	SAVE_TEST_ARRAY(_dcounter);
	SAVE_TEST_FIELD(awpn);
	SAVE_TEST_FIELD(bwpn);
	SAVE_TEST_FIELD_NOFMT(globalRAM);
	SAVE_TEST_FIELD(forced_awpn);
	SAVE_TEST_FIELD(forced_bwpn);
	SAVE_TEST_FIELD(forced_xwpn);
	SAVE_TEST_FIELD(forced_ywpn);
	SAVE_TEST_FIELD(xwpn);
	SAVE_TEST_FIELD(ywpn);
	SAVE_TEST_VECTOR(lvlswitches);
	SAVE_TEST_ARRAY(item_messages_played);
	SAVE_TEST_ARRAY(bottleSlots);

	game->saved_mirror_portal.clearUID();
	save.game->saved_mirror_portal.clearUID();
	if (game->saved_mirror_portal != save.game->saved_mirror_portal)
	{
		printf("game->saved_mirror_portal != save.game->saved_mirror_portal\n");
		return false;
	}

	SAVE_TEST_BITSTRING(gen_doscript);
	SAVE_TEST_VECTOR(gen_exitState);
	SAVE_TEST_VECTOR(gen_reloadState);
	SAVE_TEST_VECTOR_2D(gen_initd);
	SAVE_TEST_VECTOR_2D(gen_data);
	SAVE_TEST_VECTOR_2D(screen_data);
	SAVE_TEST_VECTOR(xstates);
	SAVE_TEST_VECTOR_2D(xdoors);
	SAVE_TEST_VECTOR(gen_eventstate);
	SAVE_TEST_VECTOR(gswitch_timers);
	SAVE_TEST_VECTOR_NOFMT(user_objects);
	SAVE_TEST_VECTOR_NOFMT(user_portals);
	SAVE_TEST_VECTOR(OverrideItems);

	// Now do the header.
	if (game->header != save.game->header)
	{
		printf("game->header != save.game->header\n");
		return false;
	}

#ifndef _WIN32
	// Now do the entire thing.
	if (*game != *save.game)
	{
		printf("game != save.game\n");
		return false;
	}
#endif

	// An unreadable save file must not stop the saves folder from loading. Done in a
	// temporary working directory, so the default saves folder (and no config file) is used.
	{
		auto old_cwd = fs::current_path();
		auto dir = fs::temp_directory_path() / "zc_saves_test";
		fs::remove_all(dir);
		fs::create_directories(dir / "saves");
		fs::current_path(dir);

		save_t good;
		good.game = game;
		good.header = &game->header;
		good.path = "saves/good.sav";
		good.write_to_disk = true;
		bool wrote = write_save(&good, err);
		good.game = nullptr;
		good.header = nullptr;

		std::ofstream("saves/bad.sav", std::ios::binary) << "not a save file";

		bool loaded = wrote && saves_load(err);
		int good_slots = 0, bad_slots = 0;
		for (int i = 0; loaded && i < saves_count(); i++)
		{
			if (saves_get_slot(i))
				good_slots++;
			else
				bad_slots++;
		}

		fs::current_path(old_cwd);
		fs::remove_all(dir);

		if (!loaded || good_slots != 1 || bad_slots != 1)
		{
			printf("failed unreadable save test: loaded %d, good %d, bad %d, err: %s\n", loaded, good_slots, bad_slots, err.c_str());
			return false;
		}
	}

	// A save from a newer version should say so, instead of a generic read error.
	{
		auto path = fs::temp_directory_path() / "zc_saves_test_too_new.sav";
		PACKFILE* f = pack_fopen(path.string().c_str(), F_WRITE_PACKED);
		bool wrote = f && p_mputl(ID_SAVEGAME, f) && p_iputw(V_SAVEGAME + 1, f);
		if (f)
			pack_fclose(f);

		save_t too_new;
		std::string load_err;
		bool loaded = wrote && load_from_save_file_expect_one(ReadMode::Header, path, too_new, load_err);
		fs::remove(path);

		if (!wrote || loaded || load_err.find("newer version") == std::string::npos)
		{
			printf("failed too-new save test: wrote %d, loaded %d, err: %s\n", wrote, loaded, load_err.c_str());
			return false;
		}
	}

	// Saving moves the old save into the backup folder, numbered after the newest backup
	// there, and then deletes the oldest backups past the limit.
	{
		auto old_cwd = fs::current_path();
		auto dir = fs::temp_directory_path() / "zc_saves_test_backups";
		fs::remove_all(dir);
		fs::create_directories(dir / "saves/backup/save");
		fs::current_path(dir);
		for (int i = 1; i <= 12; i++)
			std::ofstream(fmt::format("saves/backup/save/save-backup-{:03}.sav", i), std::ios::binary) << "old backup";
		std::ofstream("saves/backup/save/unrelated.txt", std::ios::binary) << "keep me";
		std::ofstream("saves/save.sav", std::ios::binary) << "old save";

		auto list_backups = [] {
			std::vector<std::string> names;
			for (auto& entry : fs::directory_iterator("saves/backup/save"))
				names.push_back(entry.path().filename().string());
			std::sort(names.begin(), names.end());
			return names;
		};

		save_t s;
		s.game = game;
		s.header = &game->header;
		s.path = "saves/save.sav";
		s.write_to_disk = true;
		std::string write_err;
		bool wrote = write_save(&s, write_err, 3);
		auto after_first = list_backups();
		std::ifstream in("saves/backup/save/save-backup-013.sav", std::ios::binary);
		std::string newest((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
		in.close();
		wrote = wrote && write_save(&s, write_err, 0);
		auto after_second = list_backups();
		bool save_exists = fs::exists("saves/save.sav");

		// A standalone game's save can have any extension.
		std::ofstream("saves/other.dat", std::ios::binary) << "old save";
		s.path = "saves/other.dat";
		wrote = wrote && write_save(&s, write_err, 3) && write_save(&s, write_err, 3);
		bool kept_both = fs::exists("saves/backup/other/other-backup-001.dat") && fs::exists("saves/backup/other/other-backup-002.dat");
		s.game = nullptr;
		s.header = nullptr;

		fs::current_path(old_cwd);
		fs::remove_all(dir);

		std::vector<std::string> expected_first = {"save-backup-011.sav", "save-backup-012.sav", "save-backup-013.sav", "unrelated.txt"};
		std::vector<std::string> expected_second = {"unrelated.txt"};
		if (!wrote || after_first != expected_first || newest != "old save" || after_second != expected_second || !save_exists || !kept_both)
		{
			printf("failed save backup test: wrote %d, kept both: %d, err: %s, first: %s, second: %s, newest: %s\n",
				wrote, kept_both, write_err.c_str(), fmt::format("{}", fmt::join(after_first, ",")).c_str(),
				fmt::format("{}", fmt::join(after_second, ",")).c_str(), newest.c_str());
			return false;
		}
	}

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
	// When the disk refuses a write (here a file size limit stands in for a full disk),
	// saving should fail and say why, and leave the existing save alone. Once with a small
	// save, which only reaches the disk when the file is closed, and once with big global
	// arrays, which reach it while they are written.
	for (bool big : {false, true})
	{
		auto old_cwd = fs::current_path();
		auto dir = fs::temp_directory_path() / "zc_saves_test_write_error";
		fs::remove_all(dir);
		fs::create_directories(dir / "saves");
		fs::current_path(dir);
		std::ofstream("saves/save.sav", std::ios::binary) << "old save";

		gamedata* g = new gamedata();
		if (big)
		{
			g->globalRAM.resize(1);
			g->globalRAM[0].Resize(100000);
			for (int i = 0; i < 100000; i++)
				g->globalRAM[0][i] = i * 7919;
		}

		save_t s;
		s.game = g;
		s.header = &g->header;
		s.path = "saves/save.sav";
		s.write_to_disk = true;

		struct rlimit old_limit;
		getrlimit(RLIMIT_FSIZE, &old_limit);
		struct rlimit limit = old_limit;
		limit.rlim_cur = 64;
		auto old_handler = signal(SIGXFSZ, SIG_IGN);
		setrlimit(RLIMIT_FSIZE, &limit);
		std::string write_err;
		bool wrote = write_save(&s, write_err);
		setrlimit(RLIMIT_FSIZE, &old_limit);
		signal(SIGXFSZ, old_handler);

		std::ifstream in("saves/save.sav", std::ios::binary);
		std::string contents((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
		in.close();

		s.game = nullptr;
		s.header = nullptr;
		delete g;
		fs::current_path(old_cwd);
		fs::remove_all(dir);

		std::string reason = std::generic_category().message(EFBIG);
		if (wrote || write_err.find(reason) == std::string::npos || contents != "old save")
		{
			printf("failed write error test (big: %d): wrote %d, err: %s, old save kept: %d\n", big, wrote, write_err.c_str(), contents == "old save");
			return false;
		}
	}
#endif

	return true;
}
