// Glass container around a tab bar and the windows below it. All coordinates are monitor pixels, all colors premultiplied.
precision highp float;

uniform highp vec4 rect;           // x, y, w, h
uniform highp vec4 radii;          // top left, top right, bottom left, bottom right
uniform highp float power;
uniform highp vec4 island;         // tab strip narrower than the windows, if w > 0
uniform highp float islandRadius;
uniform highp float foot;          // concave corners between island and windows
uniform highp float footBase;
uniform highp float base;          // end of the tab strip, start of the separator
uniform highp vec2 gap;            // from, to: the separator leaves this out, the selected tab draws its own line there

uniform highp vec4 cells[16];      // contents of the windows, which stay visible
uniform highp vec4 cellRadii[16];  // top left, top right, bottom left, bottom right
uniform int cellCount;
uniform int ringCell;              // window marked as focused, -1 for none

uniform highp vec4 stripColor;
uniform highp vec4 fillColor;
uniform highp vec4 seamColor;      // line between two windows
uniform highp vec4 rimColor;
uniform highp vec4 separatorColor;
uniform highp vec4 ringColor;
uniform highp vec4 hintColor;
uniform int hint;                  // side of `ringCell` where the next window opens: 1 right, 2 bottom
uniform highp float rimWidth;
uniform highp float separatorWidth;
uniform highp float ringWidth;
uniform float ringOpacity;
uniform float opacity;

// Container around this one: its outline and its selected tab stay on top
uniform highp vec4 parentRect;     // w = 0 if there is none
uniform highp vec4 parentRadii;
uniform highp float parentRim;
uniform highp vec4 parentRing;     // its focused window with the border, w = 0 if there is none
uniform float parentRingOpacity;
uniform highp vec3 parentTab;      // from, to, bottom

uniform highp float shadowAlpha;
uniform highp float shadowRange;
uniform highp float shadowOffset;

uniform sampler2D blurTex;
uniform highp vec2 monitorSize;

varying highp vec2 pixCoord;
varying highp vec2 monitorTexCoord;

const float AA = 0.58758063398831095317;

float sdBox(vec2 p, vec4 r, vec4 rad, float pw) {
	vec2 c = r.xy + r.zw * 0.5;
	float rr = p.y < c.y ? (p.x < c.x ? rad.x : rad.y) : (p.x < c.x ? rad.z : rad.w);
	vec2 q = abs(p - c) - (r.zw * 0.5 - rr);
	vec2 m = max(q, 0.0);
	float l = (m.x > 0.0 && m.y > 0.0) ? pow(pow(m.x, pw) + pow(m.y, pw), 1.0 / pw) : max(m.x, m.y);
	return min(max(q.x, q.y), 0.0) + l - rr;
}

float cover(float d) { return 1.0 - smoothstep(-AA, AA, d); }

float container(vec2 p) {
	float d = sdBox(p, rect, radii, power);
	if (island.z > 0.0) {
		d = min(d, sdBox(p, island, vec4(islandRadius, islandRadius, 0.0, 0.0), power));
		if (foot > 0.0 && p.y >= footBase - foot && p.y <= footBase + foot) {
			float side = min(p.x - (island.x - foot), island.x + island.z + foot - p.x);
			if (side >= 0.0) d = min(d, foot - length(vec2(side, p.y - (footBase - foot))));
		}
	}
	return d;
}

float falloff(float d) { return shadowAlpha * pow(clamp(1.0 - d / shadowRange, 0.0, 1.0), 3.0); }

void main() {
	vec2 p = monitorTexCoord * monitorSize;
	vec2 ps = p - vec2(0.0, shadowOffset);

	float d = container(p);
	float outside = 1.0;
	float ring = 1000.0;
	vec4 ringed = vec4(0.0);

	for (int i = 0; i < 16; i++) {
		if (i >= cellCount) break;
		float dc = sdBox(p, cells[i], cellRadii[i], power);
		outside *= 1.0 - cover(dc);
		if (i == ringCell) {
			ring = dc;
			ringed = cells[i];
		}
	}

	vec4 color = p.y < base ? stripColor : fillColor;
	if (p.y >= base && p.y < base + separatorWidth && (p.x < gap.x || p.x > gap.y)) color = separatorColor + color * (1.0 - separatorColor.a);

	if (p.y >= base + separatorWidth) color = seamColor + color * (1.0 - seamColor.a);

	vec4 rim = rimColor;
	if (ring < 1000.0) {
		float covered = cover(ring - ringWidth);
		color = mix(color, ringColor, covered * ringOpacity);
		rim = mix(rim, ringColor, covered * ringOpacity);
		if ((hint == 1 && p.x > ringed.x + ringed.z - 1.0) || (hint == 2 && p.y > ringed.y + ringed.w - 1.0)) {
			color = mix(color, hintColor, covered);
			rim = mix(rim, hintColor, covered);
		}
	}

	color = mix(rim, color, cover(d + rimWidth));
	color += texture2D(blurTex, monitorTexCoord) * (1.0 - color.a);
	color *= cover(d);

	if (shadowAlpha > 0.0) {
		float s = falloff(container(ps));
		color.a += s * (1.0 - color.a);
	}

	if (parentRect.z > 0.0) {
		outside *= cover(sdBox(p, parentRect, parentRadii, power) + parentRim);
		if (p.y < parentTab.z && p.x > parentTab.x && p.x < parentTab.y) outside = 0.0;
		if (parentRing.z > 0.0) outside *= 1.0 - parentRingOpacity * cover(sdBox(p, parentRing, vec4(0.0), power));
	}

	gl_FragColor = color * outside * opacity;
}
