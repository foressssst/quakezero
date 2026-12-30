#version 450

layout(push_constant) uniform Transform {
	mat4 mvp;
};

layout(location = 0) in vec3 in_position;
layout(location = 8) in mat4 late_turn;

out gl_PerVertex {
	invariant vec4 gl_Position;
};

void main() {
	gl_Position = late_turn * (mvp * vec4(in_position, 1.0));

}
