// Outdoor terrain (theory 10, "Terrain Color"): the colour is computed here from the
// slope and the height of each pixel, with flat colours that match the low-poly models.
// A soft tileable grey noise breaks the flat ground, and fog melts the far mountains
// into the sky (the fog colour is the sky's horizon colour).

varying vec3 v_world_position;
varying vec3 v_normal;

uniform vec3 u_plain_color;
uniform vec3 u_slope_color;
uniform vec3 u_peak_color;
uniform float u_max_height;

uniform sampler2D u_noise;
uniform float u_noise_tiling;    // repeats per metre
uniform float u_noise_strength;  // 0 = no noise

uniform vec3 u_light_direction;
uniform vec3 u_camera_position;
uniform vec3 u_fog_color;
uniform float u_fog_start;
uniform float u_fog_end;

void main()
{
	vec3 normal = normalize(v_normal);

	// 0 on flat ground, about 0.3 on a 45 degree wall.
	float slope = 1.0 - normal.y;
	float height = clamp(v_world_position.y / max(u_max_height, 0.001), 0.0, 1.0);
	vec3 albedo = mix(u_plain_color, u_slope_color, smoothstep(0.06, 0.28, slope));
	albedo = mix(albedo, u_peak_color, smoothstep(0.4, 0.85, height) * 0.85);

	// Two scales of the same tileable noise, so the repetition is hard to see.
	vec2 uv = v_world_position.xz * u_noise_tiling;
	float noise = texture2D(u_noise, uv).r * 0.6 + texture2D(u_noise, uv * 0.23 + vec2(0.37, 0.71)).r * 0.4;
	albedo *= 1.0 + u_noise_strength * (noise * 2.0 - 1.0);

	// Same sun as arkfall_lit.fs; flat ground keeps the brightness the map had before.
	float diffuse = max(dot(normal, normalize(u_light_direction)), 0.0);
	vec3 lit = albedo * (0.2 + 0.7 * diffuse);

	float distance_to_camera = length(v_world_position - u_camera_position);
	float fog = smoothstep(u_fog_start, u_fog_end, distance_to_camera);
	gl_FragColor = vec4(mix(lit, u_fog_color, fog), 1.0);
}
