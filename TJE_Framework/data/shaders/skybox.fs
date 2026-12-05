varying vec3 v_direction;

uniform samplerCube u_sky;

void main()
{
	gl_FragColor = vec4(textureCube(u_sky, normalize(v_direction)).rgb, 1.0);
}
