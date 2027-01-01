#pragma once

#include <optional>
#include <utility>
#include "render/pass/PassElement.hpp"
#include "render.hpp"
class Hy3TabGroup;
class Hy3TabBar;

#include <list>
#include <vector>

#include <hyprland/src/plugins/PluginAPI.hpp>
#include <hyprland/src/render/Renderer.hpp>
#include <hyprland/src/render/Texture.hpp>

struct Hy3TabGroupWrapper {
	UP<Hy3TabGroup> inner;

	Hy3TabGroupWrapper();
	Hy3TabGroupWrapper(UP<Hy3TabGroup> tg);
	Hy3TabGroupWrapper(Hy3TabGroupWrapper&&);
	Hy3TabGroupWrapper& operator=(Hy3TabGroupWrapper&&);
	~Hy3TabGroupWrapper();

	void release();
	Hy3TabGroupWrapper& operator=(UP<Hy3TabGroup> tg);

	Hy3TabGroup* operator->() { return inner.get(); }
	Hy3TabGroup* get() { return inner.get(); }
	operator bool() const { return inner.get() != nullptr; }
};

#include "Hy3Node.hpp"

struct Hy3TabBarEntry {
	std::string window_title;
	bool destroying = false;
	SP<Render::ITexture> texture;
	PHLANIMVAR<float> active;
	PHLANIMVAR<float> focused;
	PHLANIMVAR<float> urgent;
	PHLANIMVAR<float> active_monitor;
	PHLANIMVAR<float> offset;       // 0.0-1.0 of total bar
	PHLANIMVAR<float> width;        // 0.0-1.0 of total bar
	PHLANIMVAR<float> vertical_pos; // 0.0-1.0, user specified direction
	PHLANIMVAR<float> fade_opacity; // 0.0-1.0
	Hy3TabBar& tab_bar;
	Hy3Node* node; // only used for comparison. do not deref.
	int lastIndex = -1;

	struct {
		float scale = 0.0;
		std::string window_title;
		int full_logical_width = 0;
		float render_width = 0;

		std::string text_font;
		int font_height = 0;

		int texture_x_offset = 0;
		int texture_y_offset = 0;
		int texture_width = 0;
		int texture_height = 0;

		int logical_width = 0;
		int logical_height = 0;
	} last_render;

	Hy3TabBarEntry(Hy3TabBar&, Hy3Node&);
	bool operator==(const Hy3Node&) const;
	bool operator==(const Hy3TabBarEntry&) const;

	void setActive(bool);
	void setFocused(bool);
	void setUrgent(bool);
	void setWindowTitle(std::string);
	void setMonitorActive(bool);
	void beginDestroy();
	void unDestroy();
	bool shouldRemove();
	void render(Render::CRenderContext& ctx, float scale, CBox& box, float opacity_mul, Hy3ContainerData* container);

private:
	void renderText(Render::CRenderContext& ctx, float scale, CBox& box, float opacity);
	CHyprColor mergeColors(
	    const CHyprColor& active,
	    const CHyprColor& focused,
	    const CHyprColor& urgent,
	    const CHyprColor& locked,
	    const CHyprColor& inactiveMonitor,
	    const CHyprColor& inactive
	);
};

class Hy3TabBar {
public:
	bool destroy = false;
	bool dirty = true;
	bool damaged = true;
	PHLANIMVAR<float> fade_opacity;
	PHLANIMVAR<float> locked;
	// The monitor this bar resides on
	MONITORID monitor_id = MONITOR_INVALID;

	Hy3TabBar();
	void beginDestroy();
	void damageBox(const Vector2D* position, const Vector2D* size);

	void tick();
	void updateNodeList(std::list<UP<Hy3Node>>& nodes);
	void updateAnimations(bool warp = false);
	void setSize(Vector2D);

	std::list<Hy3TabBarEntry> entries;

private:
	Vector2D size;

	// Tab bar entries take a reference to `this`.
	Hy3TabBar(Hy3TabBar&&) = delete;
	Hy3TabBar(const Hy3TabBar&) = delete;
};

class Hy3TabPassElement: public IPassElement {
public:
	Hy3TabPassElement(Hy3TabGroup* group): group(group) {}

	const char* passName() override { return "Hy3TabPassElement"; }
	std::vector<UP<IPassElement>> draw(Render::CRenderContext& ctx) override;
	bool needsLiveBlur(Render::CRenderContext& ctx) override { return false; }
	ePassElementType type() override { return EK_CUSTOM; }
	bool needsPrecomputeBlur(Render::CRenderContext& ctx) override;
	std::optional<CBox> boundingBox(Render::CRenderContext& ctx) override;

private:
	Hy3TabGroup* group;
};

class Hy3TabGroup {
public:
	PHLWINDOW target_window = nullptr;
	PHLWORKSPACE workspace = nullptr;
	bool hidden = false;
	Hy3TabBar bar;
	PHLANIMVAR<Vector2D> pos;
	PHLANIMVAR<Vector2D> size;
	PHLANIMVAR<float> ring_opacity; // of the border around the focused window
	WP<Hy3TabGroup> self;

	// Factory: creates a tab group, sets self WP, registers in g_tabGroups.
	static UP<Hy3TabGroup> create(Hy3Node& node);

	// initialize a group with the given node. UB if node is not a group.
	Hy3TabGroup(Hy3Node&);

	// update tab bar with node position and data. UB if node is not a group.
	void updateWithGroup(Hy3Node&, bool warp);
	void tick();
	std::pair<CBox, CBox> getRenderBB(Render::CRenderContext& ctx) const;
	// render the scaled tab bar on the current monitor.
	void renderTabBar(Render::CRenderContext& ctx);
	// draws the top corners of a window in this group again without rounding, so that it joins the tab bar
	// window of this group that Hyprland draws last
	PHLWINDOW lastDrawnWindow() const;
	void squareCorners(Render::CRenderContext& ctx, PHLWINDOW window);
	// group whose container is around this one, if any
	Hy3TabGroup* parentGroup() const;
	// logical area of the tabs, without the padding of the panel
	CBox tabArea() const;
	// logical area covered by the container including its shadow
	CBox damageArea() const;

private:
	// Visible windows and nested tab groups below the tab bar
	struct Cell {
		PHLWINDOWREF window;
		CBox box; // only for tab groups
	};

	std::vector<PHLWINDOWREF> stencil_windows;
	std::vector<Cell> cells;
	CBox group_box;
	int last_hint = 0;
	float last_split = 0;
	PHLWINDOWREF ring_window;
	Hy3ContainerData container; // as drawn last

	static void findCells(Hy3Node& node, std::vector<Cell>& cells);
	CBox windowBox(PHLWINDOW window) const;
	// visible windows in here and in nested groups, with their rounded corners
	std::vector<std::pair<PHLWINDOW, std::array<bool, 4>>> allWindows() const;
	// top left, top right, bottom left, bottom right
	std::array<bool, 4> roundedCorners(const CBox& box) const;
	// The same for this container: nested in another one, it only has the corners of that one
	std::array<bool, 4> containerCorners() const;
	void renderPanel(Render::CRenderContext& ctx, float opacity, Hy3ContainerData& data);
	// groove around the tabs and lines between them
	void renderDividers(Render::CRenderContext& ctx, float opacity);
	void updateRing();
	// whether the focus is in this group or in a nested one
	bool active() const;
	// 1 if the focus is only on a part of the visible windows, which has its own outline then. In between during the animation
	float focusInSplit() const;
	// whether the group is gone and only fades out
	bool released() const;
	Vector2D last_workspace_offset;
	Vector2D last_pos;
	Vector2D last_size;

	Hy3TabGroup();

	// moving a Hy3TabGroup will unregister any active animations
	Hy3TabGroup(Hy3TabGroup&&) = delete;

	// UB if node is not a group.
	void updateStencilWindows(Hy3Node&);
};
