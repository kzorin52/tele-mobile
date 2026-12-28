#version 450

layout(location = 0) in vec2 position;
layout(location = 1) in vec2 v_texcoordIn;
layout(location = 2) in vec4 v_colorIn;

layout(location = 0) out vec2 v_texcoord;
layout(location = 1) out vec4 v_color;

void main() {
	v_texcoord = v_texcoordIn;
	v_color = v_colorIn;
	gl_Position = vec4(position, 0.0, 1.0);
}
