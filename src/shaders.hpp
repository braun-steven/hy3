#pragma once

#include <GLES2/gl2.h>
#include <hyprland/src/render/OpenGL.hpp>
#include <hyprland/src/render/Shader.hpp>

class Hy3Shaders {
public:
	struct {
		SP<CShader> program;
		GLint proj;
		GLint monitorSize;
		GLint pixelOffset;
		GLint pixelSize;
		GLint applyBlur;
		GLint blurTex;
		GLint opacity;
		GLint fillColor;
		GLint borderColor;
		GLint borderWidth;
		GLint outerRadius;
	} tab;

	struct {
		SP<CShader> program;
		GLint rect;
		GLint radii;
		GLint power;
		GLint island;
		GLint islandRadius;
		GLint foot;
		GLint footBase;
		GLint base;
		GLint gap;
		GLint parentRect;
		GLint parentRadii;
		GLint parentRim;
		GLint parentTab;
		GLint parentRing;
		GLint parentRingOpacity;
		GLint seamColor;
		GLint cells;
		GLint cellRadii;
		GLint cellCount;
		GLint ringCell;
		GLint stripColor;
		GLint fillColor;
		GLint rimColor;
		GLint separatorColor;
		GLint ringColor;
		GLint hintColor;
		GLint hint;
		GLint rimWidth;
		GLint separatorWidth;
		GLint ringWidth;
		GLint ringOpacity;
		GLint opacity;
		GLint shadowAlpha;
		GLint shadowRange;
		GLint shadowOffset;
		GLint blurTex;
		GLint monitorSize;
		GLint pixelOffset;
		GLint pixelSize;
		GLint proj;
	} container;

	struct {
		SP<CShader> program;
		GLint rect;
		GLint radius;
		GLint foot;
		GLint footBase;
		GLint bottom;
		GLint separatorTop;
		GLint separatorColor;
		GLint clipRect;
		GLint clipRadii;
		GLint clipPower;
		GLint ringed;
		GLint ringWidth;
		GLint ringOpacity;
		GLint fillColor;
		GLint borderColor;
		GLint borderWidth;
		GLint opacity;
		GLint monitorSize;
		GLint pixelOffset;
		GLint pixelSize;
		GLint proj;
	} shape;

	static Hy3Shaders* instance();

private:
	Hy3Shaders();
};
