#include "TabGroup.hpp"
#include <limits>
#include <optional>
#include <utility>
#include <vector>

#include <GLES2/gl2.h>
#include <cairo/cairo.h>
#include <hyprgraphics/color/Color.hpp>
#include <hyprland/src/Compositor.hpp>
#include <hyprland/src/desktop/state/FocusState.hpp>
#include <hyprland/src/config/ConfigManager.hpp>
#include <hyprland/src/desktop/DesktopTypes.hpp>
#include <hyprland/src/workspace/HLWorkspace.hpp>
#include <hyprland/src/desktop/view/window/WindowPresentation.hpp>
#include <hyprland/src/desktop/view/types/Geometric.hpp>
#include <hyprland/src/desktop/view/window/WindowPresentation.hpp>
#include <hyprland/src/desktop/view/types/Geometric.hpp>
#include <hyprland/src/helpers/Color.hpp>
#include <hyprland/src/animation/AnimationManager.hpp>
#include <hyprland/src/managers/input/InputManager.hpp>
#include <hyprland/src/managers/fullscreen/FullscreenController.hpp>
#include <hyprland/src/render/OpenGL.hpp>
#include <hyprland/src/render/Texture.hpp>
#include <hyprland/src/config/shared/animation/AnimationTree.hpp>
#include <hyprutils/math/Box.hpp>
#include <hyprutils/math/Region.hpp>
#include <hyprutils/memory/SharedPtr.hpp>
#include <pango/pangocairo.h>
#include <pixman.h>

#include "log.hpp"
#include "globals.hpp"
#include "render.hpp"
#include "render/Context.hpp"
#include "render/Renderer.hpp"
#include "render/pass/PassElement.hpp"
#include "render/pass/SurfacePassElement.hpp"
#include <hyprland/src/desktop/view/WLSurface.hpp>
#include <hyprland/src/protocols/core/Compositor.hpp>

using Hyprgraphics::CColor;
using Desktop::View::IGeometric;

// This is a workaround CHyprColor not having working arithmetic operator...
template <typename... Args>
CHyprColor merge_colors(Args... colors) {
	auto merge_oklab = []<typename... Args2>(Args2... colors) {
		return CColor::SOkLab {
		    .l = ((colors.first * colors.second.l) + ...),
		    .a = ((colors.first * colors.second.a) + ...),
		    .b = ((colors.first * colors.second.b) + ...),
		};
	};

	auto oklab = merge_oklab(std::make_pair(colors.first, colors.second.asOkLab())...);
	auto alpha = ((colors.first * colors.second.a) + ...);

	// the alpha is linear, otherwise use the fact that CColor can take an OkLab and do the correct
	// conversion to an rgb
	return CHyprColor(Hyprgraphics::CColor(oklab), alpha);
}

constexpr std::pair<double, double>
tab_entry_geometry(double group_width, double padding, bool outer, double offset, double width) {
	if (outer) return {offset * group_width + padding * 0.5, width * group_width - padding};
	return {offset * (group_width + padding), width * (group_width + padding) - padding};
}

static_assert(tab_entry_geometry(100, 20, false, 0.0, 0.25) == std::pair {0.0, 10.0});
static_assert(tab_entry_geometry(100, 20, false, 0.75, 0.25) == std::pair {90.0, 10.0});

Hy3TabBarEntry::Hy3TabBarEntry(Hy3TabBar& tab_bar, Hy3Node& node): tab_bar(tab_bar), node(&node) {
	auto& mgr = Animation::mgr();
	mgr->createAnimation(
	    0.0F,
	    this->active,
	    Config::animationTree()->getAnimationPropertyConfig("fadeSwitch"),
	    AVARDAMAGE_NONE
	);

	mgr->createAnimation(
	    0.0F,
	    this->focused,
	    Config::animationTree()->getAnimationPropertyConfig("fadeSwitch"),
	    AVARDAMAGE_NONE
	);

	mgr->createAnimation(
	    0.0F,
	    this->urgent,
	    Config::animationTree()->getAnimationPropertyConfig("fadeSwitch"),
	    AVARDAMAGE_NONE
	);

	mgr->createAnimation(
	    0.0F,
	    this->active_monitor,
	    Config::animationTree()->getAnimationPropertyConfig("fadeSwitch"),
	    AVARDAMAGE_NONE
	);

	mgr->createAnimation(
	    -1.0F,
	    this->offset,
	    Config::animationTree()->getAnimationPropertyConfig("windowsMove"),
	    AVARDAMAGE_NONE
	);

	mgr->createAnimation(
	    -1.0F,
	    this->width,
	    Config::animationTree()->getAnimationPropertyConfig("windowsMove"),
	    AVARDAMAGE_NONE
	);

	mgr->createAnimation(
	    1.0F,
	    this->vertical_pos,
	    Config::animationTree()->getAnimationPropertyConfig("windowsMove"),
	    AVARDAMAGE_NONE
	);

	mgr->createAnimation(
	    0.0F,
	    this->fade_opacity,
	    Config::animationTree()->getAnimationPropertyConfig("windowsMove"),
	    AVARDAMAGE_NONE
	);

	auto update_callback = [this](auto) { this->tab_bar.dirty = true; };

	this->active->setUpdateCallback(update_callback);
	this->focused->setUpdateCallback(update_callback);
	this->urgent->setUpdateCallback(update_callback);
	this->active_monitor->setUpdateCallback(update_callback);
	this->focused->setUpdateCallback(update_callback);
	this->offset->setUpdateCallback(update_callback);
	this->width->setUpdateCallback(update_callback);
	this->vertical_pos->setUpdateCallback(update_callback);
	this->fade_opacity->setUpdateCallback(update_callback);

	this->window_title = node.getTitle();
	*this->urgent = node.isUrgent();

	*this->vertical_pos = 0.0;
	*this->fade_opacity = 1.0;
}

bool Hy3TabBarEntry::operator==(const Hy3Node& node) const { return this->node == &node; }

bool Hy3TabBarEntry::operator==(const Hy3TabBarEntry& entry) const {
	return this->node == entry.node;
}

void Hy3TabBarEntry::setActive(bool active) {
	if (this->active->goal() != active) {
		*this->active = active;
	}
}

void Hy3TabBarEntry::setFocused(bool focused) {
	if (this->focused->goal() != focused) {
		*this->focused = focused;
	}
}

void Hy3TabBarEntry::setUrgent(bool urgent) {
	if (urgent && this->focused->goal() == 1.0) urgent = false;
	if (this->urgent->goal() != urgent) {
		*this->urgent = urgent;
	}
}

void Hy3TabBarEntry::setWindowTitle(std::string title) {
	if (this->window_title != title) {
		this->window_title = title;
		this->tab_bar.dirty = true;
	}
}

void Hy3TabBarEntry::setMonitorActive(bool monitorActive) {
	if (this->active_monitor->goal() != monitorActive) {
		*this->active_monitor = monitorActive;
	}
}

void Hy3TabBarEntry::beginDestroy() {
	this->destroying = true;
	*this->vertical_pos = 1.0;
	*this->fade_opacity = 0.0;
}

void Hy3TabBarEntry::unDestroy() {
	this->destroying = false;
	*this->vertical_pos = 0.0;
	*this->fade_opacity = 1.0;
}

bool Hy3TabBarEntry::shouldRemove() {
	return this->destroying && (this->vertical_pos->value() == 1.0 || this->width->value() == 0.0);
}

void Hy3TabBarEntry::render(Render::CRenderContext& ctx, float scale, CBox& box, float opacity_mul, Hy3ContainerData* container) {
	auto opacity = opacity_mul * this->fade_opacity->value();

	// clang-format off
	static const auto s_radius = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:radius");
	static const auto border_width = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:border_width");
	static const auto s_opacity = CConfigValue<Config::FLOAT>("plugin:hy3:tabs:opacity");
	static const auto blur = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:blur");
	static const auto col_active = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:colors:active");
	static const auto col_border_active = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:colors:active_border");
	static const auto col_focused = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:colors:focused");
	static const auto col_border_focused = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:colors:focused_border");
	static const auto col_urgent = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:colors:urgent");
	static const auto col_border_urgent = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:colors:urgent_border");
	static const auto col_locked = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:colors:locked");
	static const auto col_border_locked = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:colors:locked_border");
	static const auto col_active_alt_monitor = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:colors:active_alt_monitor");
	static const auto col_border_active_alt_monitor = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:colors:active_alt_monitor_border");
	static const auto col_inactive = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:colors:inactive");
	static const auto col_border_inactive = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:colors:inactive_border");
	// clang-format on

	auto radius = std::min((double) *s_radius * scale, std::min(box.width * 0.5, box.height * 0.5));

	auto color =
	    this->mergeColors(*col_active, *col_focused, *col_urgent, *col_locked, *col_active_alt_monitor, *col_inactive);

	auto border_color = this->mergeColors(
	    *col_border_active,
	    *col_border_focused,
	    *col_border_urgent,
	    *col_border_locked,
	    *col_border_active_alt_monitor,
	    *col_border_inactive
	);

	box.round();

	// sometimes enabled before our renderer is called
	Render::GL::g_pHyprOpenGL->scissor(ctx, nullptr);

	static const auto shape = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:shape");

	if (container && *shape != 0) {
		static const auto foot = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:foot");
		static const auto underline = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:underline");

		Hy3ShapeData data;
		data.opacity = opacity * *s_opacity;
		data.fill = color;
		data.border = border_color;
		data.border_width = std::round(*border_width * scale);
		data.bottom = container->content;
		data.rect = box;
		// Continues below its visible end, so that it has no border there
		data.rect.h = data.bottom - box.y + 40 * scale;

		if (*shape == 1) {
			data.radius = radius;
			data.foot = *foot * scale;
			data.foot_base = container->base;
		} else if (*shape == 2) {
			data.clip = container->rect;
			data.clip.expand(-container->rim_width);
			// Nested in another container, the corners can be square
			for (int i = 0; i < 2; i++)
				data.clip_radii[i] = container->rounded[i] ? container->radius - container->rim_width : 0;
			// The separator runs across all tabs, as a lighter edge in the color of each
			data.separator_top = container->base;
			data.bottom = container->base + container->separator_width;
			data.separator = container->separator;
			data.clip_power = container->power;
			if (container->ring_cell >= 0) {
				data.ringed = container->cells[container->ring_cell].box;
				data.ring_width = container->ring_width;
				data.ring_opacity = container->ring_opacity;
			}
		} else {
			this->renderText(ctx, scale, box, 0); // measures the text
			auto width = std::min<double>(this->last_render.logical_width + 16 * scale, box.w);
			auto height = std::round(*underline * scale);
			data.rect = CBox(box.x + (box.w - width) * 0.5, data.bottom - height, width, height + 10);
			data.radius = height;
			data.fill = border_color;
			data.border_width = 0;
		}

		if (data.fill.a > 0 || data.border.a > 0) Hy3Render::renderShape(ctx, data);
		if (this->focused->goal() == 1.0) {
			container->tab_from = data.rect.x - data.foot;
			container->tab_to = data.rect.x + data.rect.w + data.foot;
		}
		if (*shape == 2) {
			// A nested container must not cover any part of the separator
			container->tab_from = container->rect.x;
			container->tab_to = container->rect.x + container->rect.w;
		}
		this->renderText(ctx, scale, box, opacity);
		return;
	}

	if (!container || color.a > 0 || border_color.a > 0) Hy3Render::renderTab(
	    ctx,
	    box,
	    opacity * *s_opacity,
	    *blur && !container, // the container is blurred already
	    color,
	    border_color,
	    *border_width,
	    radius
	);

	this->renderText(ctx, scale, box, opacity);
}

void Hy3TabBarEntry::renderText(Render::CRenderContext& ctx, float scale, CBox& box, float opacity) {
	// clang-format off
	static const auto render_text = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:render_text");
	static const auto text_center = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:text_center");
	static const auto text_font = CConfigValue<Config::STRING>("plugin:hy3:tabs:text_font");
	static const auto text_height = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:text_height");
	static const auto text_padding = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:text_padding");
	static const auto col_text_active = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:colors:active_text");
	static const auto col_text_focused = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:colors:focused_text");
	static const auto col_text_urgent = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:colors:urgent_text");
	static const auto col_text_locked = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:colors:locked_text");
	static const auto col_text_active_alt_monitor = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:colors:active_alt_monitor_text");
	static const auto col_text_inactive = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:colors:inactive_text");
	// clang-format on

	if (!*render_text) {
		if (this->texture) this->texture.reset();
		return;
	}

	auto padding = *text_padding * scale;
	auto width = box.width - padding * 2;

	if (!this->texture
	    // clang-format off
	    || this->last_render.window_title != this->window_title
			|| this->last_render.text_font != *text_font
	    || this->last_render.font_height != *text_height
			|| this->last_render.scale != scale
	    // clang-format on
	    // If render width was smaller than full render width and size changed,
	    // the text is probably ellipsized and needs to be recalculated.
	    || (width != this->last_render.render_width
	        && (width < this->last_render.full_logical_width
	            || this->last_render.logical_width != this->last_render.full_logical_width)))
	{
		this->last_render.window_title = this->window_title;
		this->last_render.text_font = *text_font;
		this->last_render.font_height = *text_height;
		this->last_render.scale = scale;
		this->last_render.render_width = width;

		auto* font_map = pango_cairo_font_map_get_default();
		auto* context = pango_font_map_create_context(font_map);
		auto* layout = pango_layout_new(context);
		pango_layout_set_text(layout, this->window_title.c_str(), -1);

		auto* font_desc = pango_font_description_from_string((*text_font).c_str());
		pango_font_description_set_size(font_desc, *text_height * scale * PANGO_SCALE);
		pango_layout_set_font_description(layout, font_desc);
		pango_font_description_free(font_desc);

		PangoRectangle ink_extents;
		PangoRectangle logical_extents;

		pango_layout_get_extents(layout, &ink_extents, &logical_extents);
		this->last_render.full_logical_width = PANGO_PIXELS(logical_extents.width);

		pango_layout_set_width(layout, width * PANGO_SCALE);
		pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);

		pango_layout_get_extents(layout, &ink_extents, &logical_extents);

		auto ink_x = PANGO_PIXELS(ink_extents.x);
		auto ink_y = PANGO_PIXELS(ink_extents.y);
		auto ink_width = PANGO_PIXELS(ink_extents.width);
		auto ink_height = PANGO_PIXELS(ink_extents.height);

		this->last_render.logical_width = PANGO_PIXELS(logical_extents.width);
		this->last_render.logical_height = PANGO_PIXELS(logical_extents.height);

		this->last_render.texture_x_offset = ink_x;
		this->last_render.texture_y_offset = ink_y;
		this->last_render.texture_width = ink_width;
		this->last_render.texture_height = ink_height;

		auto cairo_surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, ink_width, ink_height);
		auto cairo = cairo_create(cairo_surface);

		cairo_save(cairo);
		cairo_set_operator(cairo, CAIRO_OPERATOR_CLEAR);
		cairo_paint(cairo);
		cairo_restore(cairo);

		cairo_set_source_rgba(cairo, 1, 1, 1, 1);
		cairo_move_to(cairo, -ink_x, -ink_y);

		pango_cairo_update_layout(cairo, layout);
		pango_cairo_show_layout(cairo, layout);

		cairo_surface_flush(cairo_surface);

		g_object_unref(layout);
		g_object_unref(context);

		this->texture = g_pHyprRenderer->createTexture(cairo_surface);

		cairo_destroy(cairo);
		cairo_surface_destroy(cairo_surface);
	}

	auto x_offset =
	    *text_center ? box.w * 0.5 - this->last_render.logical_width * 0.5 : *text_padding;

	auto y_offset = box.h * 0.5 - this->last_render.logical_height * 0.5;

	auto texture_box = CBox {
	    box.x + x_offset + this->last_render.texture_x_offset,
	    box.y + y_offset + this->last_render.texture_y_offset,
	    this->last_render.texture_width,
	    this->last_render.texture_height,
	};

	texture_box.round();

	auto c = mergeColors(
	    *col_text_active,
	    *col_text_focused,
	    *col_text_urgent,
	    *col_text_locked,
	    *col_text_active_alt_monitor,
	    *col_text_inactive
	);

	glBlendFunc(GL_CONSTANT_COLOR, GL_ONE_MINUS_SRC_ALPHA);
	glBlendColor(c.r, c.g, c.b, c.a);

	Render::GL::g_pHyprOpenGL->renderTexture(ctx, this->texture, texture_box, { .a = opacity });

	glBlendColor(1, 1, 1, 1);
	glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
}

CHyprColor Hy3TabBarEntry::mergeColors(
    const CHyprColor& active,
    const CHyprColor& focused,
    const CHyprColor& urgent,
    const CHyprColor& locked,
    const CHyprColor& active_alt_monitor,
    const CHyprColor& inactive
) {
	auto active_v = this->active->value();
	auto urgent_v = std::max(0.0f, this->urgent->value() - active_v);
	auto focused_v = std::max(0.0f, this->focused->value() - active_v - urgent_v);
	auto locked_v = std::max(0.0f, this->tab_bar.locked->value() - active_v - urgent_v - focused_v);
	auto inactive_v = 1.0f - (active_v + urgent_v + focused_v + locked_v);

	auto active_monitor_v = this->active_monitor->value();
	auto active_alt_monitor_v = active_v * (1.0 - active_monitor_v);
	active_v *= active_monitor_v;

	return merge_colors(
	    std::make_pair(active_v, active),
	    std::make_pair(urgent_v, urgent),
	    std::make_pair(focused_v, focused),
	    std::make_pair(locked_v, locked),
	    std::make_pair(active_alt_monitor_v, active_alt_monitor),
	    std::make_pair(inactive_v, inactive)
	);
}

Hy3TabBar::Hy3TabBar() {
	auto& mgr = Animation::mgr();
	mgr->createAnimation(
	    1.0f,
	    this->fade_opacity,
	    Config::animationTree()->getAnimationPropertyConfig("windowsMove"),
	    AVARDAMAGE_NONE
	);

	mgr->createAnimation(
	    0.0F,
	    this->locked,
	    Config::animationTree()->getAnimationPropertyConfig("fadeSwitch"),
	    AVARDAMAGE_NONE
	);

	this->fade_opacity->setUpdateCallback([this](auto) { this->dirty = true; });
	this->locked->setUpdateCallback([this](auto) { this->dirty = true; });
}

void Hy3TabBar::beginDestroy() {
	for (auto& entry: this->entries) {
		entry.beginDestroy();
	}
}

void Hy3TabBar::tick() {
	auto iter = this->entries.begin();

	while (iter != this->entries.end()) {
		if (iter->shouldRemove()) {
			iter = this->entries.erase(iter);
		} else {
			if (iter->active_monitor->isBeingAnimated()) {
				this->dirty = true;
			}

			iter = std::next(iter);
		}
	}

	if (this->entries.empty()) this->destroy = true;
}

void Hy3TabBar::updateNodeList(std::list<UP<Hy3Node>>& nodes) {
	std::list<Hy3TabBarEntry> pool;
	pool.splice(pool.begin(), this->entries);

	for (auto node = nodes.begin(); node != nodes.end(); ++node) {
		auto match = std::find_if(pool.begin(), pool.end(), [&node](auto& entry) {
			return **node == entry;
		});

		if (match != pool.end()) {
			match->node = node->get();
			this->entries.splice(this->entries.end(), pool, match);
		}
	}

	// TODO: index match is wrong if a move results in the addition of a node and destruction of another in one op
	auto entry = this->entries.begin();
	int node_index = 0;
	for (auto node = nodes.begin(); node != nodes.end(); ++node, ++node_index) {
		if (entry != this->entries.end() && entry->node == node->get()) {
			++entry;
			continue;
		}

		auto match = std::find_if(pool.begin(), pool.end(), [&node_index](auto& entry) {
			return entry.lastIndex == node_index;
		});

		if (match != pool.end()) {
			match->node = node->get();
			this->entries.splice(entry, pool, match);
		}
	}

	entry = this->entries.begin();
	node_index = 0;
	for (auto node = nodes.begin(); node != nodes.end(); ++node, ++node_index) {
		if (entry == this->entries.end() || entry->node != node->get()) {
			entry = this->entries.emplace(entry, *this, **node);
		}

		entry->unDestroy();
		entry->lastIndex = node_index;

		auto* parent = (*node)->parent.get();
		auto& parent_group = parent->as_group();
		auto parent_focused = parent->isIndirectlyFocused();

		entry->setFocused(
		    parent_group.focused_child == node->get() || (parent_group.group_focused && parent_focused)
		);

		auto active = parent_focused && (parent_group.focused_child == node->get() || parent_group.group_focused);
		entry->setActive(active);

		auto last_monitor = Desktop::focusState()->monitor();
		entry->setMonitorActive(active && (!last_monitor || (*node)->layout()->monitor() == last_monitor));

		entry->setUrgent((*node)->isUrgent());
		entry->setWindowTitle((*node)->getTitle());

		entry = std::next(entry);
	}

	while (!pool.empty()) {
		auto it = pool.begin();
		if (!it->destroying) it->beginDestroy();
		if (it->shouldRemove()) {
			pool.erase(it);
		} else {
			this->entries.splice(this->entries.end(), pool, it);
		}
	}
}

void Hy3TabBar::updateAnimations(bool warp) {
	int active_entries = 0;
	for (auto& entry: this->entries) {
		if (!entry.destroying) active_entries++;
	}

	float entry_width = active_entries == 0 ? 0.0 : 1.0 / active_entries;
	float offset = 0.0;

	auto entry = this->entries.begin();
	while (entry != this->entries.end()) {
		if (warp) {
			if (entry->width->goal() == 0.0) {
				// this->entries.erase(entry++);
				entry = std::next(entry);
				continue;
			}

			entry->offset->setValueAndWarp(offset);
			entry->width->setValueAndWarp(entry_width);
		} else {
			auto warp_init = entry->offset->goal() == -1.0;

			if (warp_init) {
				entry->offset->setValueAndWarp(offset);
				entry->width->setValueAndWarp(entry->vertical_pos->value() == 0.0 ? 0.0 : entry_width);
			}

			if (!entry->destroying) {
				if (entry->offset->goal() != offset) *entry->offset = offset;
				if ((warp_init || entry->width->goal() != 0.0) && entry->width->goal() != entry_width)
					*entry->width = entry_width;
			}
		}

		if (!entry->destroying) offset += entry->width->goal();
		entry = std::next(entry);
	}
}

void Hy3TabBar::setSize(Vector2D size) {
	if (size == this->size) return;
	this->size = size;
}

UP<Hy3TabGroup> Hy3TabGroup::create(Hy3Node& node) {
	auto up = makeUnique<Hy3TabGroup>(node);
	up->self = WP<Hy3TabGroup>(up);
	g_tabGroups.push_back(up->self);
	return up;
}

Hy3TabGroupWrapper::Hy3TabGroupWrapper() = default;
Hy3TabGroupWrapper::Hy3TabGroupWrapper(UP<Hy3TabGroup> tg): inner(std::move(tg)) {}
Hy3TabGroupWrapper::Hy3TabGroupWrapper(Hy3TabGroupWrapper&&) = default;
Hy3TabGroupWrapper& Hy3TabGroupWrapper::operator=(Hy3TabGroupWrapper&&) = default;
Hy3TabGroupWrapper::~Hy3TabGroupWrapper() { release(); }

void Hy3TabGroupWrapper::release() {
	if (inner.get()) {
		inner->bar.beginDestroy();
		g_destroyingTabGroups.push_back(std::move(inner));
	}
}

Hy3TabGroupWrapper& Hy3TabGroupWrapper::operator=(UP<Hy3TabGroup> tg) {
	release();
	inner = std::move(tg);
	return *this;
}

Hy3TabGroup::Hy3TabGroup(Hy3Node& node) {
	auto& mgr = Animation::mgr();

	mgr->createAnimation(
	    Vector2D(0, 0),
	    this->pos,
	    Config::animationTree()->getAnimationPropertyConfig("windowsMove"),
	    AVARDAMAGE_NONE
	);

	mgr->createAnimation(
	    Vector2D(0, 0),
	    this->size,
	    Config::animationTree()->getAnimationPropertyConfig("windowsMove"),
	    AVARDAMAGE_NONE
	);

	// Starts with the border that the window had outside of the group
	this->ring_window = Desktop::focusState()->window();
	mgr->createAnimation(
	    1.0F,
	    this->ring_opacity,
	    Config::animationTree()->getAnimationPropertyConfig("border"),
	    AVARDAMAGE_NONE
	);
	this->ring_opacity->setUpdateCallback([this](auto) { this->bar.dirty = true; });

	this->updateWithGroup(node, true);
	this->pos->warp();
	this->size->warp();
	this->bar.monitor_id = node.layout()->workspace()->m_monitor->m_id;
}

void Hy3TabGroup::updateWithGroup(Hy3Node& node, bool warp) {
	static const auto bar_height = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:height");

	auto tpos = node.visualBox.pos();
	this->group_box = node.visualBox;
	auto tsize = Vector2D(node.visualBox.w, *bar_height);

	this->hidden = node.hidden;
	if (this->pos->goal() != tpos) {
		*this->pos = tpos;
		if (warp) this->pos->warp();
	}

	if (this->size->goal() != tsize) {
		*this->size = tsize;
		if (warp) this->size->warp();
	}

	this->bar.updateNodeList(node.as_group().children);
	this->bar.updateAnimations(warp);

	auto locked = node.as_group().locked;
	if (this->bar.locked->goal() != locked) *this->bar.locked = locked;

	if (node.as_group().focused_child != nullptr) {
		this->updateStencilWindows(*node.as_group().focused_child);
	}

	if (this->bar.dirty) this->tick();
}

void Hy3TabBar::damageBox(const Vector2D* position, const Vector2D* size) {
	auto box = CBox {position->x, position->y, size->x, size->y};
	// Either a rounding error or an issue below makes this necessary.
	box.expand(1);
	g_pHyprRenderer->damageBox(box);
	this->damaged = true;
}

bool Hy3TabGroup::released() const {
	return std::ranges::all_of(this->bar.entries, [](auto& entry) { return entry.destroying; });
}

// With a single window, the outline of the container marks the focus and the border of the window fades out
void Hy3TabGroup::updateRing() {
	auto focused = Desktop::focusState()->window();
	if (std::ranges::none_of(this->cells, [&](auto& cell) { return cell.window && cell.window.lock() == focused; }))
		focused = nullptr;

	// A group that is going away gives the border back to the window
	float goal = this->released() || this->cells.size() > 1 ? 1.0 : 0.0;

	if (this->ring_window.lock() != focused) {
		this->ring_window = focused;
		this->ring_opacity->setValueAndWarp(goal);
		this->bar.dirty = true;
	} else if (this->ring_opacity->goal() != goal) {
		*this->ring_opacity = goal;
	}
}

bool Hy3TabGroup::active() const {
	return std::ranges::any_of(this->bar.entries, [](auto& entry) {
		return entry.active->goal() == 1.0 && entry.active_monitor->goal() == 1.0;
	});
}

float Hy3TabGroup::focusInSplit() const {
	if (!this->active()) return 0.0;

	auto focused = Desktop::focusState()->window();
	if (std::ranges::any_of(this->cells, [&](auto& cell) { return cell.window && cell.window.lock() == focused; }))
		return this->ring_opacity->value();

	for (auto& other: g_tabGroups) {
		if (!other || other->hidden || other->released() || other->parentGroup() != this || !other->active()) continue;
		return this->cells.size() > 1 ? 1.0 : other->focusInSplit();
	}
	return 0.0;
}

void Hy3TabGroup::tick() {
	static const auto enter_from_top = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:from_top");
	static const auto padding = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:padding");
	static const auto no_gaps_when_only = CConfigValue<Config::INTEGER>("plugin:hy3:no_gaps_when_only");

	this->bar.tick();
	this->updateRing();

	if (valid(this->workspace) && this->workspace->m_monitor) {
		auto has_fullscreen = Fullscreen::controller()->hasFullscreen(this->workspace);

		if (!has_fullscreen && *no_gaps_when_only) {
			auto* hy3 = hy3InstanceForWorkspace(this->workspace);
			auto root_node = hy3 ? hy3->getWorkspaceRootGroup(this->workspace.get()) : nullptr;
			has_fullscreen = root_node != nullptr && root_node->as_group().children.size() == 1
			              && root_node->as_group().children.front()->is_target();
		}

		if (has_fullscreen) {
			if (this->bar.fade_opacity->goal() != 0.0) *this->bar.fade_opacity = 0.0;
		} else {
			if (this->bar.fade_opacity->goal() != 1.0) *this->bar.fade_opacity = 1.0;
		}

		if (bar.monitor_id != this->workspace->m_monitor->m_id) {
			bar.monitor_id = this->workspace->m_monitor->m_id;
			bar.dirty = true;
		}

		auto workspaceOffset = this->workspace->m_renderOffset->value();
		if (this->last_workspace_offset != workspaceOffset) {
			// First we damage the area where the bar was during the previous
			// tick, cleaning up after ourselves
			auto pos = this->last_pos + this->last_workspace_offset;
			auto size = this->last_size;
			this->bar.damageBox(&pos, &size);

			// Then we damage the current position of the bar, to avoid seeing
			// glitches with animations disabled
			pos = this->pos->value() + workspaceOffset;
			size = this->size->value();
			this->bar.damageBox(&pos, &size);

			this->last_workspace_offset = workspaceOffset;
		}

		if (this->workspace->m_alpha->isBeingAnimated()) {
			auto pos = this->pos->value();
			auto size = this->size->value();
			this->bar.damageBox(&pos, &size);
		}
	}

	static const auto panel = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:panel:enabled");
	static const auto hint = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:panel:hint");
	auto split = *panel ? this->focusInSplit() : 0.0f;
	if (*panel && (this->bar.dirty || this->bar.destroy || this->last_hint != *hint || this->last_split != split)) {
		g_pHyprRenderer->damageBox(this->damageArea());
		this->last_hint = *hint;
		this->last_split = split;
	}

	auto pos = this->pos->value();
	auto size = this->size->value();

	if (this->last_pos != pos || this->last_size != size) {
		this->bar.damageBox(&this->last_pos, &this->last_size);
		this->last_pos = pos;
		this->last_size = size;
	}

	if (this->bar.destroy || this->bar.dirty) {
		// damage any area that could be covered by bar in/out animations
		size.y = size.y * 2 + *padding;
		if (*enter_from_top) {
			pos.y -= *padding;
		}

		this->bar.damageBox(&pos, &size);
		this->bar.dirty = false;
	}
}

std::pair<CBox, CBox> Hy3TabGroup::getRenderBB(Render::CRenderContext& ctx) const {
	auto* monitor = ctx.m_data.pMonitor.get();
	auto scale = monitor->m_scale;

	auto pos = this->pos->value() - monitor->m_position;
	auto size = this->size->value();

	if (valid(this->workspace)) {
		pos = pos + this->workspace->m_renderOffset->value();
	}

	auto box = CBox(pos, size);
	auto scaledBox = box.copy().scale(scale);

	return std::make_pair(box, scaledBox);
}

void Hy3TabGroup::renderTabBar(Render::CRenderContext& ctx) {
	static const auto window_rounding = CConfigValue<Config::INTEGER>("decoration:rounding");
	static const auto enter_from_top = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:from_top");
	static const auto padding = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:padding");
	static const auto padding_horizontal =
	    CConfigValue<Config::INTEGER>("plugin:hy3:tabs:padding_horizontal");
	static const auto padding_outer = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:padding_outer");

	auto [box, scaledBox] = this->getRenderBB(ctx);

	auto* monitor = ctx.m_data.pMonitor.get();
	auto scale = monitor->m_scale;

	if (!this->bar.damaged) {
		pixman_region32 damage;
		pixman_region32_init(&damage);

		pixman_region32_intersect_rect(
		    &damage,
		    ctx.m_data.damage.pixman(),
		    scaledBox.x,
		    scaledBox.y,
		    scaledBox.width,
		    scaledBox.height
		);

		this->bar.damaged = pixman_region32_not_empty(&damage);
		pixman_region32_fini(&damage);
	}

	static const auto panel = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:panel:enabled");
	if (*panel) this->bar.damaged = true; // drawing is limited to the damaged area anyway
	if (!this->bar.damaged || this->bar.destroy) return;
	this->bar.damaged = false;

	this->bar.setSize(scaledBox.size());

	auto fade_opacity = this->bar.fade_opacity->value()
	                  * (valid(this->workspace) ? this->workspace->m_alpha->value() : 1.0);

	// Not limited by the stencil below, which would leave the border of the windows visible until the animation ends
	auto panel_opacity = fade_opacity;
	if (this->released()) {
		float visible = 0;
		for (auto& entry: this->bar.entries) visible = std::max(visible, entry.fade_opacity->value());
		panel_opacity *= visible;
	}
	if (*panel && panel_opacity > 0.0) this->renderPanel(ctx, panel_opacity, this->container);

	auto render_stencil = this->bar.fade_opacity->isBeingAnimated();

	if (!render_stencil) {
		for (auto& entry: this->bar.entries) {
			if (entry.vertical_pos->isBeingAnimated()) {
				render_stencil = true;
				break;
			}
		}
	}

	if (render_stencil) {
		ctx.m_data.currentFB->bind();
		glEnable(GL_STENCIL_TEST);
		glStencilMask(0xff);
		glClearStencil(0);
		glClear(GL_STENCIL_BUFFER_BIT);
		glStencilFunc(GL_ALWAYS, 1, 0xff);
		glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);

		glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);

		// Flat tabs reach below the separator, which is in the place of the window's border
		static const auto shape = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:shape");
		auto keep_border = !*panel || *shape != 2;

		for (auto windowref: this->stencil_windows) {
			if (!valid(windowref)) continue;
			auto window = windowref.lock();

			auto wpos = window->position(IGeometric::GEOMETRIC_CURRENT) - monitor->m_position
			          + (window->m_workspace ? window->m_workspace->m_renderOffset->value() : Vector2D());

			auto wsize = window->size(IGeometric::GEOMETRIC_CURRENT);

			CBox window_box = {wpos.x, wpos.y, wsize.x, wsize.y};
			auto border = window->presentation().borderSize();
			auto radius = sc<int>(*window_rounding) + border;
			if (keep_border) window_box.expand(border);
			// scaleBox(&window_box, scale);
			window_box.scale(scale);

			if (window_box.width > 0 && window_box.height > 0)
				Render::GL::g_pHyprOpenGL->renderRect(ctx, window_box, CHyprColor(0, 0, 0, 0), { .round = radius });
		}

		glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

		glStencilMask(0x00);
		glStencilFunc(GL_EQUAL, 0, 0xff);
		glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
	}

	auto horizontal_padding = *padding_horizontal < 0 ? *padding : *padding_horizontal;

	if (*panel && fade_opacity > 0.0) {
		this->renderDividers(ctx, panel_opacity);
		auto offset = box.pos() - this->pos->value();
		box = this->tabArea().translate(offset);
		scaledBox = box.copy().scale(scale).round();
	}

	auto render_entry = [&](Hy3TabBarEntry& entry) {
		auto [entry_x, entry_width] = tab_entry_geometry(
		    box.w,
		    horizontal_padding,
		    *padding_outer,
		    entry.offset->value(),
		    entry.width->value()
		);
		Vector2D entry_pos = {
		    (box.x + entry_x) * scale,
		    scaledBox.y
		        + ((entry.vertical_pos->value() * (box.h + *padding) * scale)
		           * (*enter_from_top ? -1 : 1)),
		};
		Vector2D entry_size = {
		    entry_width * scale,
		    scaledBox.h,
		};
		if (entry_size.x < 0 || entry_size.y < 0 || fade_opacity == 0.0) return;

		CBox box = {
		    entry_pos.x,
		    entry_pos.y,
		    entry_size.x,
		    entry_size.y,
		};

		box.round();
		entry.render(ctx, scale, box, fade_opacity, *panel ? &this->container : nullptr);
	};

	for (auto& entry: this->bar.entries) {
		if (entry.focused->goal() == 1.0) continue;
		render_entry(entry);
	}

	for (auto& entry: this->bar.entries) {
		if (entry.focused->goal() == 0.0) continue;
		render_entry(entry);
	}

	if (render_stencil) {
		glClearStencil(0);
		glStencilMask(0xff);
		glClear(GL_STENCIL_BUFFER_BIT);
		glDisable(GL_STENCIL_TEST);
		glStencilFunc(GL_ALWAYS, 1, 0xff);
	}
}

std::vector<UP<IPassElement>> Hy3TabPassElement::draw(Render::CRenderContext& ctx) {
	this->group->renderTabBar(ctx);
	return {};
}

bool Hy3TabPassElement::needsPrecomputeBlur(Render::CRenderContext& ctx) {
	// clang-format off
	static const auto s_opacity = CConfigValue<Config::FLOAT>("plugin:hy3:tabs:opacity");
	static const auto blur = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:blur");
	static const auto col_active = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:colors:active");
	static const auto col_border_active = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:colors:active_border");
	static const auto col_focused = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:colors:focused");
	static const auto col_border_focused = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:colors:focused_border");
	static const auto col_urgent = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:colors:urgent");
	static const auto col_border_urgent = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:colors:urgent_border");
	static const auto col_locked = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:colors:locked");
	static const auto col_border_locked = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:colors:locked_border");
	static const auto col_inactive = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:colors:inactive");
	static const auto col_border_inactive = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:colors:inactive_border");
	// clang-format on

	static const auto panel = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:panel:enabled");
	if (*panel) return true;
	if (!*blur) return false;
	if (*s_opacity < 1.0) return false;

	auto needsblur = [](const auto& col) { return CHyprColor(*col).a < 1.0; };
	return needsblur(col_active) || needsblur(col_border_active) || needsblur(col_focused)
	    || needsblur(col_border_focused) || needsblur(col_urgent) || needsblur(col_border_urgent)
	    || needsblur(col_locked) || needsblur(col_border_locked) || needsblur(col_inactive)
	    || needsblur(col_border_inactive);
}

std::optional<CBox> Hy3TabPassElement::boundingBox(Render::CRenderContext& ctx) {
	static const auto panel = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:panel:enabled");
	auto bar = this->group->getRenderBB(ctx).first;
	if (!*panel) return bar;
	auto area = this->group->damageArea();
	return area.translate(bar.pos() - this->group->pos->value());
}

void findOverlappingWindows(Hy3Node& node, float height, std::vector<PHLWINDOWREF>& windows) {
	switch (node.type()) {
	case Hy3NodeType::Target: windows.push_back(node.as_window()); break;
	case Hy3NodeType::Group:
		auto& group = node.as_group();

		switch (group.layout) {
		case Hy3GroupLayout::Root:
		case Hy3GroupLayout::SplitH:
			for (auto& node: group.children) {
				findOverlappingWindows(*node, height, windows);
			}
			break;
		case Hy3GroupLayout::SplitV:
			for (auto& node: group.children) {
				findOverlappingWindows(*node, height, windows);
				height -= node->visualBox.h;
				if (height <= 0) break;
			}
			break;
		case Hy3GroupLayout::Tabbed:
			// assume the height of that node's tab bar already pushes it out of range
			break;
		}
	}
}

void Hy3TabGroup::updateStencilWindows(Hy3Node& group) {
	this->stencil_windows.clear();
	findOverlappingWindows(group, this->size->goal().y, this->stencil_windows);
	this->cells.clear();
	findCells(group, this->cells);
}

void Hy3TabGroup::findCells(Hy3Node& node, std::vector<Cell>& cells) {
	if (node.type() == Hy3NodeType::Target) {
		cells.push_back({.window = node.as_window()});
		return;
	}

	auto& group = node.as_group();
	if (group.layout == Hy3GroupLayout::Tabbed) {
		cells.push_back({.window = {}, .box = node.visualBox});
	} else {
		for (auto& child: group.children) findCells(*child, cells);
	}
}

// On the layout, with the offset of the workspace, without the border
CBox Hy3TabGroup::windowBox(PHLWINDOW window) const {
	auto offset = window->m_workspace ? window->m_workspace->m_renderOffset->value() : Vector2D();
	return CBox(
	    window->position(IGeometric::GEOMETRIC_CURRENT) + offset,
	    window->size(IGeometric::GEOMETRIC_CURRENT)
	);
}

CBox Hy3TabGroup::damageArea() const {
	static const auto range = CConfigValue<Config::INTEGER>("decoration:shadow:range");
	return this->group_box.copy().expand(*range + 10);
}

CBox Hy3TabGroup::tabArea() const {
	// clang-format off
	static const auto panel = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:panel:enabled");
	static const auto padding = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:panel:padding");
	static const auto padding_top = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:panel:padding_top");
	static const auto padding_bottom = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:panel:padding_bottom");
	static const auto tab_width = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:panel:tab_width");
	static const auto foot = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:panel:foot");
	// clang-format on

	auto box = CBox(this->pos->value(), this->size->value());
	if (!*panel) return box;

	if (*tab_width > 0) {
		int count = 0;
		for (auto& entry: this->bar.entries) {
			if (!entry.destroying) count++;
		}
		// Leaves room for the rounded corners of the windows
		auto width = std::min<double>(count * *tab_width + *padding * 2, box.w - 2 * (*foot + 28));
		box.x += (box.w - width) * 0.5;
		box.w = width;
	}

	auto top = *padding_top < 0 ? *padding : *padding_top;
	auto bottom = *padding_bottom < 0 ? *padding : *padding_bottom;
	return CBox(box.x + *padding, box.y + top, box.w - *padding * 2, box.h - top - bottom);
}

// Only the corners in those of the container are round
std::array<bool, 4> Hy3TabGroup::roundedCorners(const CBox& box) const {
	static const auto frame = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:panel:frame");
	static const auto tab_width = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:panel:tab_width");

	auto offset = valid(this->workspace) ? this->workspace->m_renderOffset->value() : Vector2D();
	auto outer = this->group_box.copy().translate(offset);
	auto tolerance = *frame + 8;

	bool left = box.x - outer.x < tolerance;
	bool right = outer.x + outer.w - box.x - box.w < tolerance;
	bool bottom = outer.y + outer.h - box.y - box.h < tolerance;
	bool top = *tab_width > 0 && box.y - outer.y - this->size->value().y < tolerance;
	return {top && left, top && right, bottom && left, bottom && right};
}

namespace {
// Background of a corner, so that a translucent window looks the same there as everywhere else
class CornerBlurPassElement: public IPassElement {
public:
	CornerBlurPassElement(CBox box, CBox pixels): box(box), pixels(pixels) {}
	const char* passName() override { return "Hy3CornerBlurPassElement"; }
	std::vector<UP<IPassElement>> draw(Render::CRenderContext& ctx) override {
		CHyprColor clear(0, 0, 0, 0);
		Hy3Render::renderTab(ctx, this->pixels, 1.0, true, clear, clear, 0, 0);
		return {};
	}
	bool needsLiveBlur(Render::CRenderContext& ctx) override { return false; }
	bool needsPrecomputeBlur(Render::CRenderContext& ctx) override { return true; }
	ePassElementType type() override { return EK_CUSTOM; }
	std::optional<CBox> boundingBox(Render::CRenderContext& ctx) override { return this->box; }

private:
	CBox box;
	CBox pixels;
};

class CornerPassElement: public CSurfacePassElement {
public:
	using CSurfacePassElement::CSurfacePassElement;
	const char* passName() override { return "Hy3CornerPassElement"; }
	// Hyprland would skip the window itself below an opaque element
	CRegion opaqueRegion(Render::CRenderContext& ctx) override { return {}; }
	void discard(Render::CRenderContext& ctx) override {}
};
} // namespace

PHLWINDOW Hy3TabGroup::lastDrawnWindow() const {
	static const auto panel = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:panel:enabled");

	// Hyprland draws the focused window after all other tiled ones, whatever their order is
	if (*panel) {
		auto focused = Desktop::focusState()->window();
		for (auto& [window, rounded]: this->allWindows()) {
			if (window == focused) return window;
		}
	}
	return this->target_window;
}

void Hy3TabGroup::squareCorners(Render::CRenderContext& ctx, PHLWINDOW window) {
	static const auto panel = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:panel:enabled");
	if (!*panel || this->hidden || this->bar.destroy || this->released() || this->bar.fade_opacity->goal() == 0.0) return;
	if (std::ranges::none_of(this->cells, [&](auto& cell) { return cell.window.lock() == window; })) return;

	auto surface = window->wlSurface() ? window->wlSurface()->resource() : nullptr;
	if (!surface) return;

	auto monitor = ctx.m_data.pMonitor.lock();
	auto& presentation = window->presentation();
	auto rounding = presentation.rounding();
	if (rounding <= 0) return;

	auto render = presentation.renderPresentation();
	auto box = this->windowBox(window);
	auto rounded = this->roundedCorners(box);
	auto container = this->containerCorners();
	for (int i = 0; i < 4; i++) rounded[i] = rounded[i] && container[i];

	CSurfacePassElement::SRenderData data = {.pMonitor = monitor};
	data.workspacePresentation = render;
	data.pos = box.pos() + render.floatingOffset;
	data.w = std::max(box.w, 5.0);
	data.h = std::max(box.h, 5.0);
	data.fadeAlpha = render.fadeAlpha;
	data.alpha = window->m_ruleApplicator->opaque().valueOrDefault() ? 1.f : render.alpha;
	data.blur = window->shouldBlur(render);
	data.pWindow = window;

	auto pixels = box.copy().translate(-monitor->m_position).scale(monitor->m_scale).round();
	auto size = std::ceil(rounding * monitor->m_scale);

	for (int i = 0; i < 4; i++) {
		if (rounded[i]) continue;
		data.clipBox = CBox(
		    i % 2 == 0 ? pixels.x : pixels.x + pixels.w - size,
		    i < 2 ? pixels.y : pixels.y + pixels.h - size,
		    size,
		    size
		);
		if (!presentation.opaque(render))
			g_pHyprRenderer->addPassElement(
			    ctx,
			    makeUnique<CornerBlurPassElement>(data.clipBox.copy().scale(1.0 / monitor->m_scale), data.clipBox)
			);
		data.surfaceCounter = 0;
		surface->breadthfirst(
		    [&](SP<CWLSurfaceResource> s, const Vector2D& offset, void*) {
			    if (!s->m_current.texture || s->m_current.size.x < 1 || s->m_current.size.y < 1) return;
			    data.localPos = offset;
			    data.texture = s->m_current.texture;
			    data.surface = s;
			    data.mainSurface = s == surface;
			    g_pHyprRenderer->addPassElement(ctx, makeUnique<CornerPassElement>(data));
			    data.surfaceCounter++;
		    },
		    nullptr
		);
	}
}

Hy3TabGroup* Hy3TabGroup::parentGroup() const {
	static const auto panel = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:panel:enabled");
	if (!*panel) return nullptr;

	for (auto& other: g_tabGroups) {
		if (other.get() == this || !other || other->hidden || other->workspace != this->workspace) continue;
		for (auto& cell: other->cells) {
			if (!cell.window && cell.box == this->group_box) return other.get();
		}
	}
	return nullptr;
}

std::array<bool, 4> Hy3TabGroup::containerCorners() const {
	std::array<bool, 4> rounded = {true, true, true, true};
	if (auto* parent = this->parentGroup()) {
		auto outer = parent->containerCorners();
		rounded = parent->roundedCorners(this->group_box);
		for (int i = 0; i < 4; i++) rounded[i] = rounded[i] && outer[i];
	}
	return rounded;
}

std::vector<std::pair<PHLWINDOW, std::array<bool, 4>>> Hy3TabGroup::allWindows() const {
	std::vector<std::pair<PHLWINDOW, std::array<bool, 4>>> windows;
	auto container = this->containerCorners();
	auto released = this->released();
	for (auto& cell: this->cells) {
		auto window = cell.window.lock();
		if (!window) continue;
		if (released) {
			// Has its own corners again, unless it is in the container around this one now
			bool contained = std::ranges::any_of(g_tabGroups, [&](auto& other) {
				return other && other.get() != this && !other->released()
				    && std::ranges::any_of(other->cells, [&](auto& c) { return c.window.lock() == window; });
			});
			windows.emplace_back(window, std::array {!contained, !contained, !contained, !contained});
			continue;
		}
		auto rounded = this->roundedCorners(this->windowBox(window));
		for (int i = 0; i < 4; i++) rounded[i] = rounded[i] && container[i];
		windows.emplace_back(window, rounded);
	}
	for (auto& other: g_tabGroups) {
		if (!other || other->hidden || other.get() == this || other->parentGroup() != this) continue;
		auto nested = other->allWindows();
		windows.insert(windows.end(), nested.begin(), nested.end());
	}
	return windows;
}

// Blends premultiplied, so that a transparent color does not change the hue
static CHyprColor mixColors(const CHyprColor& from, const CHyprColor& to, float amount) {
	auto a = std::lerp(from.a, to.a, amount);
	if (a <= 0) return CHyprColor(0, 0, 0, 0);
	auto channel = [&](double x, double y) { return std::lerp(x * from.a, y * to.a, amount) / a; };
	return CHyprColor(channel(from.r, to.r), channel(from.g, to.g), channel(from.b, to.b), a);
}

void Hy3TabGroup::renderPanel(Render::CRenderContext& ctx, float opacity, Hy3ContainerData& data) {
	// clang-format off
	static const auto shape = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:shape");
	static const auto frame = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:panel:frame");
	static const auto foot = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:panel:foot");
	static const auto padding = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:panel:padding");
	static const auto tab_width = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:panel:tab_width");
	static const auto rim_width = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:panel:rim_width");
	static const auto separator_width = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:panel:separator_width");
	static const auto hint = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:panel:hint");
	static const auto col_fill = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:panel:color");
	static const auto col_active_strip = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:panel:active_strip");
	static const auto col_rim = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:panel:rim");
	static const auto col_active_rim = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:panel:active_rim");
	static const auto col_separator = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:panel:separator");
	static const auto col_active_separator = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:panel:active_separator");
	static const auto col_hint = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:panel:hint_color");
	static const auto shadow_enabled = CConfigValue<Config::INTEGER>("decoration:shadow:enabled");
	static const auto shadow_range = CConfigValue<Config::INTEGER>("decoration:shadow:range");
	static const auto shadow_offset = CConfigValue<Config::VEC2>("decoration:shadow:offset");
	// clang-format on

	auto last = std::exchange(data, {});

	auto* monitor = ctx.m_data.pMonitor.get();
	auto scale = monitor->m_scale;
	auto pixels = [&](CBox box) { return box.translate(-monitor->m_position).scale(scale).round(); };

	auto active = this->active();

	data.rounded = this->containerCorners();

	auto focused = Desktop::focusState()->window();
	double rounding = 0;
	// Not only from the cells, which can all be nested groups
	if (validMapped(this->target_window)) {
		auto& presentation = this->target_window->presentation();
		rounding = presentation.rounding() * scale;
		data.power = presentation.roundingPower();
		data.ring_width = std::round(presentation.borderSize() * scale);
	}

	// Nested groups are drawn on top of this container, only their windows have to stay visible
	auto content = std::numeric_limits<double>::max();
	for (auto& [window, rounded]: this->allWindows()) {
		auto own = std::ranges::any_of(this->cells, [&](auto& cell) { return cell.window.lock() == window; });
		if (own && window == focused) data.ring_cell = data.cells.size();

		Hy3ContainerData::Cell out {.box = pixels(this->windowBox(window))};
		for (int i = 0; i < 4; i++)
			out.radii[i] = rounded[i] ? window->presentation().rounding() * scale : 0;
		if (own) content = std::min(content, out.box.y);
		data.cells.push_back(out);
	}

	auto offset = valid(this->workspace) ? this->workspace->m_renderOffset->value() : Vector2D();
	auto group = this->group_box.copy().translate(offset);
	for (auto& cell: this->cells) {
		if (!cell.window)
			content = std::min(content, pixels(cell.box.copy().translate(offset)).y + data.ring_width);
	}
	data.content = content;

	data.rim_width = std::round(*rim_width * scale);
	data.separator_width = std::round(*separator_width * scale);
	data.base = content - data.separator_width;
	data.rect = pixels(group);
	data.radius = rounding + data.ring_width + *frame * scale;

	if (*tab_width > 0) {
		// The windows are the container, with the tabs on top
		auto tabs = pixels(this->tabArea().translate(offset).expand(*padding));
		auto top = content - data.ring_width;
		data.island = CBox(tabs.x, data.rect.y, tabs.w, content - data.rect.y + data.radius);
		data.island_radius = std::min(18.0 * scale, (top - data.rect.y) * 0.75);
		data.foot = *foot * scale;
		data.foot_base = top;
		data.rect.h -= top - data.rect.y;
		data.rect.y = top;
	}

	data.strip = active ? *col_active_strip : *col_fill;
	data.fill = *col_fill;
	data.seam = *frame > 0 ? CHyprColor(0, 0, 0, 0) : CHyprColor(*col_rim);
	data.ring_opacity = this->ring_opacity->value();
	data.hint = active && data.ring_cell >= 0 ? *hint : 0;
	data.hint_color = *col_hint;
	data.opacity = opacity;

	auto* parent = this->parentGroup();
	if (parent) data.parent = &parent->container;
	auto focused_part = active && parent && parent->cells.size() > 1;
	data.outlined = *shape == 2 && focused_part;

	// Only the innermost part with the focus is outlined: a window in a split, a nested group or the entire container
	auto split = this->focusInSplit();
	data.ring = *col_active_rim;
	data.rim = active ? mixColors(*col_active_rim, *col_rim, split) : *col_rim;
	data.separator = active ? mixColors(*col_active_separator, *col_separator, split) : *col_separator;
	data.over_parent = focused_part || split > 0;

	if (*shadow_enabled && !parent) {
		data.shadow_alpha = active ? 0.6 : 0.3;
		data.shadow_range = *shadow_range * scale;
		data.shadow_offset = (*shadow_offset).y * scale;
	}

	// Fades out as it was, although the settings for its windows can be different already
	if (this->released() && last.rect.w > 0) {
		data.rounded = last.rounded;
		data.radius = last.radius;
		data.shadow_alpha = last.shadow_alpha;
		data.rim = last.rim;
		data.separator = last.separator;
		data.over_parent = last.over_parent;
	}

	auto area = this->tabArea().translate(offset);

	static const auto tab_foot = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:foot");
	static const auto horizontal = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:padding_horizontal");
	static const auto outer = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:padding_outer");
	for (auto& entry: this->bar.entries) {
		if (*shape != 1 || entry.focused->goal() == 0.0) continue;
		auto [x, width] = tab_entry_geometry(area.w, *horizontal, *outer, entry.offset->value(), entry.width->value());
		auto tab = pixels(CBox(area.x + x, area.y, width, area.h));
		data.gap_from = tab.x - *tab_foot * scale;
		data.gap_to = tab.x + tab.w + *tab_foot * scale;
	}

	Hy3Render::renderContainer(ctx, data);
}

void Hy3TabGroup::renderDividers(Render::CRenderContext& ctx, float opacity) {
	static const auto shape = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:shape");
	static const auto col_divider = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:panel:divider");
	static const auto col_trough = CConfigValue<Config::INTEGER>("plugin:hy3:tabs:panel:trough");

	auto* monitor = ctx.m_data.pMonitor.get();
	auto scale = monitor->m_scale;
	auto offset = valid(this->workspace) ? this->workspace->m_renderOffset->value() : Vector2D();
	auto area = this->tabArea().translate(offset);

	auto part = [&](CBox box, double radius, const CHyprColor& color) {
		if (color.a <= 0) return;
		auto rect = box.translate(-monitor->m_position).scale(scale).round();
		Hy3Render::renderTab(ctx, rect, opacity, false, color, color, 0, radius * scale);
	};

	part(area.copy().expand(2), area.h * 0.5 + 2, *col_trough);

	// Between two tabs, except next to the selected one if that has a background
	const Hy3TabBarEntry* previous = nullptr;
	for (auto& entry: this->bar.entries) {
		if (previous && (*shape == 3 || (previous->focused->goal() == 0.0 && entry.focused->goal() == 0.0)))
			part(CBox(area.x + entry.offset->value() * area.w - 0.5, area.y + 5, 1, area.h - 10), 0, *col_divider);
		previous = &entry;
	}
}
