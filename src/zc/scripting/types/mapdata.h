#pragma once

#include "base/ints.h"

#include "core/handles.h"
#include "core/mapscr.h"
#include "../../ffc.h"
#include <cstdint>
#include <optional>

enum class mapdata_type
{
	None,
	CanonicalScreen,
	TemporaryCurrentScreen,
	TemporaryCurrentRegion,
	TemporaryScrollingScreen,
	TemporaryScrollingRegion,
};

struct mapdata
{
	mapdata_type type;
	mapscr* base_scr;
	mapscr* scr;
	int screen;
	int layer;

	bool temporary() const
	{
		return type != mapdata_type::None && type != mapdata_type::CanonicalScreen;
	}

	bool canonical() const
	{
		return type == mapdata_type::CanonicalScreen;
	}

	bool current() const
	{
		return type == mapdata_type::TemporaryCurrentRegion || type == mapdata_type::TemporaryCurrentScreen;
	}

	bool scrolling() const
	{
		return type == mapdata_type::TemporaryScrollingRegion || type == mapdata_type::TemporaryScrollingScreen;
	}

	int max_pos() const;
	rpos_handle_t resolve_pos(int pos) const;
	ffc_handle_t resolve_ffc_handle(int index) const;
	// For reading only; does not create the FFC if it doesn't exist yet.
	ffc_handle_t resolve_ffc_handle_for_read(int index) const;
	ffcdata* resolve_ffc(int index) const;
	// Const, so a getter can't write to the scratch FFC that stands in for one not created yet.
	const ffcdata* resolve_ffc_for_read(int index) const;
};

mapdata decode_mapdata_ref(int ref);
int create_mapdata_temp_ref(mapdata_type type, int screen, int layer);

int32_t mapdata_get_register(int32_t reg);
void mapdata_set_register(int32_t reg, int32_t value);
std::optional<int32_t> mapdata_run_command(word command);
