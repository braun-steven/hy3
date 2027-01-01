#include "render.hpp"

#include <GLES2/gl2.h>
#include <hyprland/src/render/OpenGL.hpp>
#include <hyprland/src/render/gl/GLTexture.hpp>
#include <hyprland/src/render/Shader.hpp>
#include <hyprutils/math/Box.hpp>
#include <hyprutils/math/Misc.hpp>
#include <hyprutils/math/Vector2D.hpp>

#include "render/Context.hpp"
#include "render/Renderer.hpp"
#include "render/Texture.hpp"
#include "shaders.hpp"

using Render::GL::g_pHyprOpenGL;
using Hyprutils::Math::CBox;

// Only draws the damaged area: translucent shapes would get darker with every partial repaint
static void drawDamaged(Render::CRenderContext& ctx) {
	ctx.m_data.damage.forEachRect([&](const auto& rect) {
		g_pHyprOpenGL->scissor(ctx, &rect, ctx.m_data.transformDamage);
		GLCALL(glDrawArrays(GL_TRIANGLE_STRIP, 0, 4));
	});
	g_pHyprOpenGL->scissor(ctx, nullptr);
}

void Hy3Render::renderTab(
    Render::CRenderContext& ctx,
    const CBox& box,
    float opacity,
    bool blur,
    const CHyprColor& fillColor,
    const CHyprColor& borderColor,
    int borderWidth,
    int radius
) {
	static auto& shader = Hy3Shaders::instance()->tab;
	auto& rdata = ctx.m_data;

	auto rbox = box;
	rdata.renderModif.applyToBox(rbox);

	const auto& monitorSize = rdata.pMonitor->m_transformedSize;
	auto monitorBox = CBox {Vector2D(), monitorSize};

	auto glMatrix = g_pHyprRenderer->projectBoxToTarget(ctx, monitorBox, Hyprutils::Math::HYPRUTILS_TRANSFORM_NORMAL);

	g_pHyprOpenGL->useShader(shader.program);

#ifndef GLES2
	glUniformMatrix3fv(shader.proj, 1, GL_TRUE, glMatrix.getMatrix().data());
#else
	glMatrix.transpose();
	glUniformMatrix3fv(shader.proj, 1, GL_FALSE, glMatrix.getMatrix().data());
#endif

	WP<Render::ITexture> blurTex;

	if (blur) {
		blurTex = g_pHyprRenderer->getBlurTexture(ctx);
		if (!blurTex) blur = false;
	}

	if (blur) {
		GLCALL(glActiveTexture(GL_TEXTURE0));
		//GLCALL(glBindTexture(blurTex->m_target, blurTex->m_texID));
		GLCALL(glBindTexture(GL_TEXTURE_2D, blurTex->m_texID));
		GLCALL(glUniform1i(shader.blurTex, 0));
	}

	GLCALL(glUniform1i(shader.applyBlur, blur));

	// premultiplied
	GLCALL(glUniform4f(
	    shader.fillColor,
	    fillColor.r * fillColor.a,
	    fillColor.g * fillColor.a,
	    fillColor.b * fillColor.a,
	    fillColor.a
	));

	if (borderWidth != 0) {
		GLCALL(glUniform4f(
		    shader.borderColor,
		    borderColor.r * borderColor.a,
		    borderColor.g * borderColor.a,
		    borderColor.b * borderColor.a,
		    borderColor.a
		));
	}

	GLCALL(glUniform2f(shader.monitorSize, monitorSize.x, monitorSize.y));
	GLCALL(glUniform2f(shader.pixelOffset, rbox.x, rbox.y));
	GLCALL(glUniform2f(shader.pixelSize, rbox.w, rbox.h));
	GLCALL(glUniform1f(shader.opacity, opacity));
	GLCALL(glUniform1f(shader.outerRadius, radius));
	GLCALL(glUniform1f(shader.borderWidth, borderWidth));

	GLCALL(glBindVertexArray(shader.program->getUniformLocation(SHADER_SHADER_VAO)));
	drawDamaged(ctx);
	GLCALL(glBindVertexArray(0));

	if (blur) {
		// GLCALL(glBindTexture(blurTex->m_target, 0));
		GLCALL(glBindTexture(GL_TEXTURE_2D, 0));
	}
}

static void setBox(GLint location, const CBox& b) { glUniform4f(location, b.x, b.y, b.w, b.h); }

static void setColor(GLint location, const CHyprColor& c) {
	glUniform4f(location, c.r * c.a, c.g * c.a, c.b * c.a, c.a);
}

template <typename Shader>
static void setupQuad(Render::CRenderContext& ctx, Shader& shader, const CBox& quad) {
	const auto& monitorSize = ctx.m_data.pMonitor->m_transformedSize;
	auto matrix = g_pHyprRenderer->projectBoxToTarget(
	    ctx,
	    CBox {Vector2D(), monitorSize},
	    Hyprutils::Math::HYPRUTILS_TRANSFORM_NORMAL
	);

	g_pHyprOpenGL->scissor(ctx, nullptr);
	g_pHyprOpenGL->useShader(shader.program);
	glUniformMatrix3fv(shader.proj, 1, GL_TRUE, matrix.getMatrix().data());
	glUniform2f(shader.monitorSize, monitorSize.x, monitorSize.y);
	glUniform2f(shader.pixelOffset, quad.x, quad.y);
	glUniform2f(shader.pixelSize, quad.w, quad.h);
}

void Hy3Render::renderContainer(Render::CRenderContext& ctx, const Hy3ContainerData& d) {
	static auto& shader = Hy3Shaders::instance()->container;

	auto blurTex = g_pHyprRenderer->getBlurTexture(ctx);
	if (!blurTex) return;

	auto quad = d.rect;
	if (d.island.w > 0) {
		quad.h += quad.y - d.island.y;
		quad.y = d.island.y;
	}
	quad.expand(d.shadow_range + d.shadow_offset + 2);
	setupQuad(ctx, shader, quad);

	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, blurTex->m_texID);
	glUniform1i(shader.blurTex, 0);

	setBox(shader.rect, d.rect);
	auto setRadii = [](GLint location, const Hy3ContainerData& d) {
		auto radius = [&](int i) { return d.rounded[i] ? d.radius : 0.0; };
		glUniform4f(location, radius(0), radius(1), radius(2), radius(3));
	};
	setRadii(shader.radii, d);

	setBox(shader.parentRect, d.parent ? d.parent->rect : CBox());
	if (d.parent) {
		setRadii(shader.parentRadii, *d.parent);
		glUniform1f(shader.parentRim, d.over_parent ? 0.0 : d.parent->rim_width);
		if (d.outlined) glUniform3f(shader.parentTab, 0, 0, 0);
		else glUniform3f(shader.parentTab, d.parent->tab_from, d.parent->tab_to, d.parent->content);
		auto ringed = d.parent->ring_cell >= 0;
		setBox(
		    shader.parentRing,
		    ringed ? d.parent->cells[d.parent->ring_cell].box.copy().expand(d.parent->ring_width) : CBox()
		);
		glUniform1f(shader.parentRingOpacity, d.parent->ring_opacity);
	}
	glUniform1f(shader.power, d.power);
	setBox(shader.island, d.island);
	glUniform1f(shader.islandRadius, d.island_radius);
	glUniform1f(shader.foot, d.foot);
	glUniform1f(shader.footBase, d.foot_base);
	glUniform1f(shader.base, d.base);
	glUniform2f(shader.gap, d.gap_from, d.gap_to);

	auto count = std::min<size_t>(d.cells.size(), 16);
	GLfloat cells[64] = {}, radii[64] = {};
	for (size_t i = 0; i < count; i++) {
		auto& cell = d.cells[i];
		cells[i * 4] = cell.box.x;
		cells[i * 4 + 1] = cell.box.y;
		cells[i * 4 + 2] = cell.box.w;
		cells[i * 4 + 3] = cell.box.h;
		for (size_t j = 0; j < 4; j++) radii[i * 4 + j] = cell.radii[j];
	}
	glUniform4fv(shader.cells, 16, cells);
	glUniform4fv(shader.cellRadii, 16, radii);
	glUniform1i(shader.cellCount, count);
	glUniform1i(shader.ringCell, d.ring_cell);
	glUniform1i(shader.hint, d.hint);

	setColor(shader.stripColor, d.strip);
	setColor(shader.fillColor, d.fill);
	setColor(shader.seamColor, d.seam);
	setColor(shader.rimColor, d.rim);
	setColor(shader.separatorColor, d.separator);
	setColor(shader.ringColor, d.ring);
	glUniform1f(shader.ringOpacity, d.ring_opacity);
	setColor(shader.hintColor, d.hint_color);
	glUniform1f(shader.rimWidth, d.rim_width);
	glUniform1f(shader.separatorWidth, d.separator_width);
	glUniform1f(shader.ringWidth, d.ring_width);
	glUniform1f(shader.opacity, d.opacity);
	glUniform1f(shader.shadowAlpha, d.shadow_alpha);
	glUniform1f(shader.shadowRange, std::max(d.shadow_range, 1.0));
	glUniform1f(shader.shadowOffset, d.shadow_offset);

	glBindVertexArray(shader.program->getUniformLocation(SHADER_SHADER_VAO));
	drawDamaged(ctx);
	glBindVertexArray(0);
	glBindTexture(GL_TEXTURE_2D, 0);
}

void Hy3Render::renderShape(Render::CRenderContext& ctx, const Hy3ShapeData& d) {
	static auto& shader = Hy3Shaders::instance()->shape;
	setupQuad(ctx, shader, d.rect.copy().expand(d.foot + 2));

	setBox(shader.rect, d.rect);
	glUniform1f(shader.radius, d.radius);
	glUniform1f(shader.foot, d.foot);
	glUniform1f(shader.footBase, d.foot_base);
	glUniform1f(shader.bottom, d.bottom);
	glUniform1f(shader.separatorTop, d.separator_top);
	setColor(shader.separatorColor, d.separator);
	setBox(shader.clipRect, d.clip);
	glUniform2f(shader.clipRadii, d.clip_radii[0], d.clip_radii[1]);
	glUniform1f(shader.clipPower, d.clip_power);
	setBox(shader.ringed, d.ringed);
	glUniform1f(shader.ringOpacity, d.ring_opacity);
	glUniform1f(shader.ringWidth, d.ring_width);
	setColor(shader.fillColor, d.fill);
	setColor(shader.borderColor, d.border);
	glUniform1f(shader.borderWidth, d.border_width);
	glUniform1f(shader.opacity, d.opacity);

	glBindVertexArray(shader.program->getUniformLocation(SHADER_SHADER_VAO));
	drawDamaged(ctx);
	glBindVertexArray(0);
}
