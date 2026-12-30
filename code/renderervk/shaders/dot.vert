#version 450

layout(push_constant) uniform Transform {
	mat4 mvp;
};

layout(set = 0, binding = 0) buffer SSBO {
	int sampled;
};

layout(location = 0) in vec3 in_position;
layout(location = 8) in mat4 late_turn;

out gl_PerVertex {
	invariant vec4 gl_Position;
	float gl_PointSize;
};

void main() {
	sampled = 0;
	gl_Position = late_turn * (mvp * vec4(in_position, 1.0));
	gl_PointSize = 1.0;
}
