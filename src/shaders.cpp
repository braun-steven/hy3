#include "shaders.hpp"
#include <string>
#include <stdexcept>

#include <GLES2/gl2.h>
#include <hyprland/src/render/OpenGL.hpp>

#include "shader_content.hpp"

Hy3Shaders::Hy3Shaders() {
	{
		auto& s = this->tab;
		s.program = makeShared<CShader>();
		if (!s.program->createProgram(std::string(SHADER_TAB_VERT), std::string(SHADER_TAB_FRAG))) {
			throw std::runtime_error("hy3 tab shader compilation fails");
		}
		auto program = s.program->program();
		s.proj = glGetUniformLocation(program, "proj");
		s.monitorSize = glGetUniformLocation(program, "monitorSize");
		s.pixelOffset = glGetUniformLocation(program, "pixelOffset");
		s.pixelSize = glGetUniformLocation(program, "pixelSize");
		s.applyBlur = glGetUniformLocation(program, "applyBlur");
		s.blurTex = glGetUniformLocation(program, "blurTex");
		s.opacity = glGetUniformLocation(program, "opacity");
		s.fillColor = glGetUniformLocation(program, "fillColor");
		s.borderColor = glGetUniformLocation(program, "borderColor");
		s.borderWidth = glGetUniformLocation(program, "borderWidth");
		s.outerRadius = glGetUniformLocation(program, "outerRadius");
	}
	{
		auto& s = this->container;
		s.program = makeShared<CShader>();
		if (!s.program->createProgram(std::string(SHADER_TAB_VERT), std::string(SHADER_CONTAINER_FRAG))) {
			throw std::runtime_error("hy3 container shader compilation fails");
		}
		auto program = s.program->program();
		s.rect = glGetUniformLocation(program, "rect");
		s.radii = glGetUniformLocation(program, "radii");
		s.power = glGetUniformLocation(program, "power");
		s.island = glGetUniformLocation(program, "island");
		s.islandRadius = glGetUniformLocation(program, "islandRadius");
		s.foot = glGetUniformLocation(program, "foot");
		s.footBase = glGetUniformLocation(program, "footBase");
		s.base = glGetUniformLocation(program, "base");
		s.parentRect = glGetUniformLocation(program, "parentRect");
		s.parentRadii = glGetUniformLocation(program, "parentRadii");
		s.parentRim = glGetUniformLocation(program, "parentRim");
		s.parentRing = glGetUniformLocation(program, "parentRing");
		s.parentRingOpacity = glGetUniformLocation(program, "parentRingOpacity");
		s.seamColor = glGetUniformLocation(program, "seamColor");
		s.parentTab = glGetUniformLocation(program, "parentTab");
		s.gap = glGetUniformLocation(program, "gap");
		s.cells = glGetUniformLocation(program, "cells");
		s.cellRadii = glGetUniformLocation(program, "cellRadii");
		s.cellCount = glGetUniformLocation(program, "cellCount");
		s.ringCell = glGetUniformLocation(program, "ringCell");
		s.stripColor = glGetUniformLocation(program, "stripColor");
		s.fillColor = glGetUniformLocation(program, "fillColor");
		s.rimColor = glGetUniformLocation(program, "rimColor");
		s.separatorColor = glGetUniformLocation(program, "separatorColor");
		s.ringColor = glGetUniformLocation(program, "ringColor");
		s.hintColor = glGetUniformLocation(program, "hintColor");
		s.hint = glGetUniformLocation(program, "hint");
		s.rimWidth = glGetUniformLocation(program, "rimWidth");
		s.separatorWidth = glGetUniformLocation(program, "separatorWidth");
		s.ringWidth = glGetUniformLocation(program, "ringWidth");
		s.ringOpacity = glGetUniformLocation(program, "ringOpacity");
		s.opacity = glGetUniformLocation(program, "opacity");
		s.shadowAlpha = glGetUniformLocation(program, "shadowAlpha");
		s.shadowRange = glGetUniformLocation(program, "shadowRange");
		s.shadowOffset = glGetUniformLocation(program, "shadowOffset");
		s.blurTex = glGetUniformLocation(program, "blurTex");
		s.monitorSize = glGetUniformLocation(program, "monitorSize");
		s.pixelOffset = glGetUniformLocation(program, "pixelOffset");
		s.pixelSize = glGetUniformLocation(program, "pixelSize");
		s.proj = glGetUniformLocation(program, "proj");
	}
	{
		auto& s = this->shape;
		s.program = makeShared<CShader>();
		if (!s.program->createProgram(std::string(SHADER_TAB_VERT), std::string(SHADER_SHAPE_FRAG))) {
			throw std::runtime_error("hy3 shape shader compilation fails");
		}
		auto program = s.program->program();
		s.rect = glGetUniformLocation(program, "rect");
		s.radius = glGetUniformLocation(program, "radius");
		s.foot = glGetUniformLocation(program, "foot");
		s.footBase = glGetUniformLocation(program, "footBase");
		s.bottom = glGetUniformLocation(program, "bottom");
		s.separatorTop = glGetUniformLocation(program, "separatorTop");
		s.separatorColor = glGetUniformLocation(program, "separatorColor");
		s.clipRect = glGetUniformLocation(program, "clipRect");
		s.clipRadii = glGetUniformLocation(program, "clipRadii");
		s.clipPower = glGetUniformLocation(program, "clipPower");
		s.ringed = glGetUniformLocation(program, "ringed");
		s.ringWidth = glGetUniformLocation(program, "ringWidth");
		s.ringOpacity = glGetUniformLocation(program, "ringOpacity");
		s.fillColor = glGetUniformLocation(program, "fillColor");
		s.borderColor = glGetUniformLocation(program, "borderColor");
		s.borderWidth = glGetUniformLocation(program, "borderWidth");
		s.opacity = glGetUniformLocation(program, "opacity");
		s.monitorSize = glGetUniformLocation(program, "monitorSize");
		s.pixelOffset = glGetUniformLocation(program, "pixelOffset");
		s.pixelSize = glGetUniformLocation(program, "pixelSize");
		s.proj = glGetUniformLocation(program, "proj");
	}
}

Hy3Shaders* Hy3Shaders::instance() {
	static auto* INSTANCE = new Hy3Shaders();
	return INSTANCE;
}
