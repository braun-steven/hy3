#pragma once
#include <hyprland/src/helpers/Color.hpp>
#include <hyprutils/math/Box.hpp>
#include <array>
#include <vector>

namespace Render {
class CRenderContext;
}

// Everything here is in monitor pixels
struct Hy3ContainerData {
	struct Cell {
		Hyprutils::Math::CBox box;
		std::array<double, 4> radii = {}; // top left, top right, bottom left, bottom right
	};

	Hyprutils::Math::CBox rect;
	double radius = 0, power = 2;
	std::array<bool, 4> rounded = {true, true, true, true}; // top left, top right, bottom left, bottom right
	Hyprutils::Math::CBox island;
	double island_radius = 0, foot = 0, foot_base = 0;
	double base = 0;
	double gap_from = 0, gap_to = 0;
	double content = 0;           // top of the windows
	double tab_from = 0, tab_to = 0; // selected tab, if it reaches the windows
	const Hy3ContainerData* parent = nullptr;
	bool outlined = false;        // next to other windows in `parent`: its top edge replaces the separator there
	bool over_parent = false;     // contains the focused part of a split, whose outline covers the one of `parent`
	std::vector<Cell> cells;
	int ring_cell = -1;
	int hint = 0;
	CHyprColor strip, fill, seam, rim, separator, ring, hint_color;
	double rim_width = 0, separator_width = 0, ring_width = 0;
	double ring_opacity = 0;
	double opacity = 1;
	double shadow_alpha = 0, shadow_range = 0, shadow_offset = 0;
};

struct Hy3ShapeData {
	Hyprutils::Math::CBox rect;
	double radius = 0, foot = 0, foot_base = 0, bottom = 1e6;
	double separator_top = 1e6; // from here to `bottom`, the separator of the container is on top of the tab
	Hyprutils::Math::CBox clip;
	std::array<double, 2> clip_radii = {}; // top left, top right
	double clip_power = 2;
	Hyprutils::Math::CBox ringed; // focused window, whose border stays visible
	double ring_width = 0, ring_opacity = 0;
	CHyprColor fill, border, separator;
	double border_width = 0;
	double opacity = 1;
};

class Hy3Render {
public:
	static void renderContainer(Render::CRenderContext& ctx, const Hy3ContainerData& data);
	static void renderShape(Render::CRenderContext& ctx, const Hy3ShapeData& data);

	static void renderTab(
	    Render::CRenderContext& ctx,
	    const Hyprutils::Math::CBox& box,
	    float opacity,
	    bool blur,
	    const CHyprColor& fillColor,
	    const CHyprColor& borderColor,
	    int borderWidth,
	    int radius
	);
};
