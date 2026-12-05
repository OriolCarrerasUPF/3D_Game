// Skybox (theory 10, "Sky Color"): a cube that always stays centred on the camera.
// The cube vertex itself is the direction used to read the cubemap.

attribute vec3 a_vertex;

uniform mat4 u_viewprojection;
uniform vec3 u_camera_position;

varying vec3 v_direction;

void main()
{
	v_direction = a_vertex;
	gl_Position = u_viewprojection * vec4(u_camera_position + a_vertex * 10.0, 1.0);
}
