// The smooth filter: draws the game's frames through OmniScale (an hqx-style
// pixel-art scaler, emulator/smooth/smooth.fs, the same one the desktop
// players use) in WebGL 2, so edges and curves come out smooth instead of
// blocky when the picture is blown up to the phone's screen.
//
// SmoothScreen.create() returns null where WebGL 2 or the shader is missing;
// the app then draws plain pixels as before.

const VERTEX = `#version 300 es
in vec2 position;
out vec2 texCoord;
void main() {
    gl_Position = vec4(position, 0.0, 1.0);
    // The frame's first row is at the top: flip y.
    texCoord = vec2(position.x + 1.0, 1.0 - position.y) * 0.5;
}`;

const FRAGMENT_HEADER = `#version 300 es
precision highp float;
precision highp int;
#define varying in
#define texture2D texture
out vec4 fragColor;
#define gl_FragColor fragColor
`;

const MAX_SCALE = 6;

export class SmoothScreen {
    static async create(canvas, shaderUrl = 'smooth.fs') {
        let source;
        try {
            const res = await fetch(shaderUrl);
            if (!res.ok) return null;
            source = await res.text();
        } catch {
            return null;
        }
        const gl = canvas.getContext('webgl2', {
            alpha: false, antialias: false, depth: false, stencil: false,
            // toDataURL (photos) reads the last frame
            preserveDrawingBuffer: true,
        });
        if (!gl) return null;
        const program = link(gl, VERTEX, FRAGMENT_HEADER + source);
        if (!program) return null;
        return new SmoothScreen(canvas, gl, program);
    }

    constructor(canvas, gl, program) {
        this.canvas = canvas;
        this.gl = gl;
        this.program = program;
        this.texW = 0;
        this.texH = 0;

        gl.useProgram(program);
        const vao = gl.createVertexArray();
        gl.bindVertexArray(vao);
        const buf = gl.createBuffer();
        gl.bindBuffer(gl.ARRAY_BUFFER, buf);
        gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([-1, -1, 1, -1, -1, 1, 1, 1]), gl.STATIC_DRAW);
        const pos = gl.getAttribLocation(program, 'position');
        gl.enableVertexAttribArray(pos);
        gl.vertexAttribPointer(pos, 2, gl.FLOAT, false, 0, 0);

        this.tex = gl.createTexture();
        gl.activeTexture(gl.TEXTURE0);
        gl.bindTexture(gl.TEXTURE_2D, this.tex);
        // The scaler reads exact source pixels; it does the blending itself.
        gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
        gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.NEAREST);
        gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
        gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
        gl.uniform1i(gl.getUniformLocation(program, 'tex'), 0);
        this.texSize = gl.getUniformLocation(program, 'texSize');
        this.outputSize = gl.getUniformLocation(program, 'outputSize');
        gl.pixelStorei(gl.UNPACK_ALIGNMENT, 1);
    }

    // How many screen pixels each game pixel gets: enough to fill the
    // canvas's size on screen at the phone's pixel density.
    // (Widescreen can crop the sides, so the taller fit counts.)
    scaleFor(w, h) {
        const c = this.canvas;
        const fit = Math.max((c.clientWidth || w * 3) / w, (c.clientHeight || h * 3) / h);
        const s = Math.ceil(fit * (globalThis.devicePixelRatio || 1));
        return Math.max(2, Math.min(MAX_SCALE, s));
    }

    // pixels: w*h RGBA bytes, top row first
    draw(pixels, w, h) {
        const gl = this.gl;
        const s = this.scaleFor(w, h);
        if (this.canvas.width !== w * s || this.canvas.height !== h * s) {
            this.canvas.width = w * s;
            this.canvas.height = h * s;
        }
        if (w !== this.texW || h !== this.texH) {
            gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, w, h, 0, gl.RGBA, gl.UNSIGNED_BYTE, pixels);
            this.texW = w;
            this.texH = h;
        } else {
            gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, w, h, gl.RGBA, gl.UNSIGNED_BYTE, pixels);
        }
        gl.viewport(0, 0, this.canvas.width, this.canvas.height);
        gl.uniform2f(this.texSize, w, h);
        gl.uniform2f(this.outputSize, this.canvas.width, this.canvas.height);
        gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
    }
}

function link(gl, vs, fs) {
    const shader = (type, src) => {
        const s = gl.createShader(type);
        gl.shaderSource(s, src);
        gl.compileShader(s);
        if (!gl.getShaderParameter(s, gl.COMPILE_STATUS)) {
            console.warn('smooth filter:', gl.getShaderInfoLog(s));
            return null;
        }
        return s;
    };
    const v = shader(gl.VERTEX_SHADER, vs);
    const f = shader(gl.FRAGMENT_SHADER, fs);
    if (!v || !f) return null;
    const p = gl.createProgram();
    gl.attachShader(p, v);
    gl.attachShader(p, f);
    gl.linkProgram(p);
    if (!gl.getProgramParameter(p, gl.LINK_STATUS)) {
        console.warn('smooth filter:', gl.getProgramInfoLog(p));
        return null;
    }
    return p;
}
