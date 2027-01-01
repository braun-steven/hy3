// Tab inside of a container. All coordinates are monitor pixels, all colors premultiplied.
precision highp float;

uniform highp vec4 rect;           // x, y, w, h
uniform highp float radius;        // top corners
uniform highp float foot;          // concave corners at the bottom
uniform highp float footBase;
uniform highp float bottom;        // cut off below
uniform highp float separatorTop;  // from here to `bottom`, the separator of the container is on top of the tab
uniform highp vec4 separatorColor;
uniform highp vec4 clipRect;       // container, whose rim stays visible
uniform highp vec2 clipRadii;      // top left, top right
uniform highp float clipPower;
uniform highp vec4 ringed;         // focused window, whose border stays visible, w = 0 if there is none
uniform highp float ringWidth;
uniform float ringOpacity;
uniform highp vec4 fillColor;
uniform highp vec4 borderColor;
uniform highp float borderWidth;
uniform float opacity;
uniform highp vec2 monitorSize;

varying highp vec2 pixCoord;
varying highp vec2 monitorTexCoord;

const float AA = 0.58758063398831095317;

float sdBox(vec2 p, vec4 r, vec2 rad, float pw) {
	vec2 c = r.xy + r.zw * 0.5;
	float rr = p.y < c.y ? (p.x < c.x ? rad.x : rad.y) : 0.0;
	vec2 q = abs(p - c) - (r.zw * 0.5 - rr);
	vec2 m = max(q, 0.0);
	float l = (m.x > 0.0 && m.y > 0.0) ? pow(pow(m.x, pw) + pow(m.y, pw), 1.0 / pw) : max(m.x, m.y);
	return min(max(q.x, q.y), 0.0) + l - rr;
}

float cover(float d) { return 1.0 - smoothstep(-AA, AA, d); }

void main() {
	vec2 p = monitorTexCoord * monitorSize;
	if (p.y > bottom) discard;

	float d = sdBox(p, rect, vec2(radius), 2.0);
	if (foot > 0.0 && p.y >= footBase - foot) {
		float side = min(p.x - (rect.x - foot), rect.x + rect.z + foot - p.x);
		if (side >= 0.0) d = min(d, foot - length(vec2(side, p.y - (footBase - foot))));
	}

	vec4 color = mix(borderColor, fillColor, borderWidth > 0.0 ? cover(d + borderWidth) : 1.0);
	color *= cover(d);
	// The container has drawn the separator already, below this tab. This color gives the same result as if it came after the tab.
	if (p.y > separatorTop) color.rgb = color.rgb * (1.0 - separatorColor.a) + separatorColor.rgb * color.a;
	if (clipRect.z > 0.0) color *= cover(sdBox(p, clipRect, clipRadii, clipPower));
	if (ringed.z > 0.0) color *= 1.0 - ringOpacity * cover(sdBox(p, ringed, vec2(0.0), clipPower) - ringWidth);
	gl_FragColor = color * opacity;
}
