#include <hyprland/src/Compositor.hpp>
#include <hyprland/src/config/values/ConfigValues.hpp>
#include <hyprland/src/plugins/PluginAPI.hpp>
#include <hyprland/src/render/Renderer.hpp>
#include <hyprland/src/render/OpenGL.hpp>
#include <hyprland/src/version.h>

#include "dispatchers.hpp"
#include "globals.hpp"
#include "TabGroup.hpp"

APICALL EXPORT std::string PLUGIN_API_VERSION() { return HYPRLAND_API_VERSION; }

APICALL EXPORT PLUGIN_DESCRIPTION_INFO PLUGIN_INIT(HANDLE handle) {
	PHANDLE = handle;

#ifndef HY3_NO_VERSION_CHECK
	const std::string COMPOSITOR_HASH = __hyprland_api_get_hash();
	const std::string CLIENT_HASH = __hyprland_api_get_client_hash();

	if (COMPOSITOR_HASH != CLIENT_HASH) {
		HyprlandAPI::addNotification(
		    PHANDLE,
		    "[hy3] hy3 was compiled for a different version of hyprland; refusing to load.",
		    CHyprColor {1.0, 0.2, 0.2, 1.0},
		    10000
		);

		throw std::runtime_error("[hy3] target hyprland version mismatch");
	}
#endif

#define CONF(NAME, TYPE, VALUE)                                                                    \
	HyprlandAPI::addConfigValueV2(PHANDLE, makeShared<Config::Values::TYPE>("plugin:hy3:" NAME, "", VALUE))

	// general
	CONF("no_gaps_when_only", Int, 0);
	CONF("node_collapse_policy", Int, 2);
	CONF("group_inset", Int, 10);
	CONF("tab_first_window", Bool, false);

	// tabs
	CONF("tabs:height", Int, 22);
	CONF("tabs:padding", Int, 5);
	CONF("tabs:padding_horizontal", Int, -1);
	CONF("tabs:padding_outer", Bool, true);
	CONF("tabs:from_top", Bool, false);
	CONF("tabs:radius", Int, 6);
	CONF("tabs:border_width", Int, 2);
	CONF("tabs:render_text", Bool, true);
	CONF("tabs:text_center", Bool, true);
	CONF("tabs:text_font", String, "Sans");
	CONF("tabs:text_height", Int, 8);
	CONF("tabs:text_padding", Int, 3);
	CONF("tabs:opacity", Float, 1.0);

	// Glass container around the tab bar and its windows, with a single outline
	CONF("tabs:shape", Int, 0); // 0 pill, 1 folder, 2 segment, 3 underline
	CONF("tabs:foot", Int, 0);
	CONF("tabs:underline", Int, 3);
	CONF("tabs:panel:enabled", Bool, false);
	CONF("tabs:panel:smart_gaps", Bool, false); // no gaps while the workspace only has one container
	CONF("tabs:panel:frame", Int, 0);
	CONF("tabs:panel:foot", Int, 0);
	CONF("tabs:panel:padding", Int, 6);
	CONF("tabs:panel:padding_top", Int, -1);
	CONF("tabs:panel:padding_bottom", Int, -1);
	CONF("tabs:panel:tab_width", Int, 0);
	CONF("tabs:panel:rim_width", Int, 2);
	CONF("tabs:panel:separator_width", Int, 1);
	CONF("tabs:panel:hint", Int, 0); // 0 none, 1 right, 2 bottom
	CONF("tabs:panel:color", Color, 0xb81c1e26);
	CONF("tabs:panel:active_strip", Color, 0xb81c1e26);
	CONF("tabs:panel:rim", Color, 0x2effffff);
	CONF("tabs:panel:active_rim", Color, 0x8cffffff);
	CONF("tabs:panel:ring", Color, 0x00000000); // focused part of a split, transparent: same as active_rim
	CONF("tabs:panel:separator", Color, 0x00000000);
	CONF("tabs:panel:active_separator", Color, 0x00000000);
	CONF("tabs:panel:divider", Color, 0x00000000);
	CONF("tabs:panel:trough", Color, 0x00000000);
	CONF("tabs:panel:hint_color", Color, 0xff64b5ff);

	CONF("tabs:blur", Bool, true);
	CONF("tabs:colors:active", Color, 0x4033ccff);
	CONF("tabs:colors:active_border", Color, 0xee33ccff);
	CONF("tabs:colors:active_text", Color, 0xffffffff);
	CONF("tabs:colors:active_alt_monitor", Color, 0x40606060);
	CONF("tabs:colors:active_alt_monitor_border", Color, 0xee808080);
	CONF("tabs:colors:active_alt_monitor_text", Color, 0xffffffff);
	CONF("tabs:colors:focused", Color, 0x40606060);
	CONF("tabs:colors:focused_border", Color, 0xee808080);
	CONF("tabs:colors:focused_text", Color, 0xffffffff);
	CONF("tabs:colors:inactive", Color, 0x20303030);
	CONF("tabs:colors:inactive_border", Color, 0xaa606060);
	CONF("tabs:colors:inactive_text", Color, 0xffffffff);
	CONF("tabs:colors:urgent", Color, 0x40ff2233);
	CONF("tabs:colors:urgent_border", Color, 0xeeff2233);
	CONF("tabs:colors:urgent_text", Color, 0xffffffff);
	CONF("tabs:colors:locked", Color, 0x40909033);
	CONF("tabs:colors:locked_border", Color, 0xee909033);
	CONF("tabs:colors:locked_text", Color, 0xffffffff);

	// autotiling
	CONF("autotile:enable", Bool, false);
	CONF("autotile:ephemeral_groups", Bool, true);
	CONF("autotile:trigger_height", Int, 0);
	CONF("autotile:trigger_width", Int, 0);
	CONF("autotile:workspaces", String, "all");

#undef CONF

	HyprlandAPI::addTiledAlgo(PHANDLE, "hy3", &typeid(Hy3Layout), []() -> UP<Layout::ITiledAlgorithm> {
		return makeUnique<Hy3Layout>();
	});

	g_renderListener = Event::bus()->m_events.render.stage.listen([](const Event::SRenderStageEvent& event) {
		static bool rendering_normally = false;
		static std::vector<Hy3TabGroup*> rendered_groups;
		static std::vector<Desktop::View::CWindow*> rendered_windows;

		switch (event.stage) {
		case RENDER_PRE_WINDOWS:
			rendering_normally = true;
			rendered_groups.clear();
			rendered_windows.clear();
			break;
		case RENDER_POST_WINDOW:
			if (!rendering_normally || !event.context) break;

			// Before the container of any group, which covers the seams
			if (auto window = event.context->get().m_data.currentWindow.lock();
			    window
			    && std::find(rendered_windows.begin(), rendered_windows.end(), window.get())
			           == rendered_windows.end())
			{
				rendered_windows.push_back(window.get());
				for (auto& wp: g_tabGroups) {
					if (auto* group = wp.get()) group->squareCorners(event.context->get(), window);
				}
			}

			// Nested groups are drawn right after the one around them, whose windows include all of theirs
			static const auto render = [](this auto& self, Render::CRenderContext& ctx, Hy3TabGroup* group) -> void {
				if (std::ranges::contains(rendered_groups, group)) return;
				g_pHyprRenderer->addPassElement(ctx, makeUnique<Hy3TabPassElement>(group));
				rendered_groups.push_back(group);
				for (auto& wp: g_tabGroups) {
					auto* nested = wp.get();
					if (nested && nested != group && !nested->hidden && nested->parentGroup() == group) self(ctx, nested);
				}
			};

			for (auto& wp: g_tabGroups) {
				auto* entry = wp.get();
				if (entry && !entry->hidden
				    && !entry->parentGroup()
				    && entry->lastDrawnWindow() == event.context->get().m_data.currentWindow.lock())
				{
					render(event.context->get(), entry);
				}
			}
			break;
		case RENDER_POST_WINDOWS: rendering_normally = false; break;
		default: break;
		}
	});

	g_tickListener = Event::bus()->m_events.tick.listen([]() {
		for (auto& wp: g_tabGroups) {
			if (auto* tg = wp.get()) tg->tick();
		}
		std::erase_if(g_destroyingTabGroups, [](auto& up) { return up->bar.destroy; });
		std::erase_if(g_tabGroups, [](auto& wp) { return !wp; });
	});

	g_windowTitleListener = Event::bus()->m_events.window.title.listen([](PHLWINDOW window) {
		if (!window) return;
		auto* hy3 = hy3InstanceForWorkspace(window->m_workspace);
		if (!hy3) return;
		auto* node = hy3->getNodeFromWindow(window.get());
		if (!node) return;
		node->updateTabBarRecursive();
	});

	g_urgentListener = Event::bus()->m_events.window.urgent.listen([](PHLWINDOW window) {
		if (!window) return;
		window->m_hints |= Desktop::View::WINDOW_HINT_URGENT;
		auto* hy3 = hy3InstanceForWorkspace(window->m_workspace);
		if (!hy3) return;
		auto* node = hy3->getNodeFromWindow(window.get());
		if (!node) return;
		node->updateTabBarRecursive();
	});

	registerDispatchers();

	HyprlandAPI::reloadConfig();

	return {"hy3", "i3 like layout for hyprland", "outfoxxed", "0.1"};
}

APICALL EXPORT void PLUGIN_EXIT() {
	g_renderListener.reset();
	g_tickListener.reset();
	g_windowTitleListener.reset();
	g_urgentListener.reset();

	g_tabGroups.clear();
	g_destroyingTabGroups.clear();
}
