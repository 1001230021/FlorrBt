import { detachmentFilter } from "./entity_detachment_renderer.js";
import { detachmentOpacity } from "./native_ghost_renderer.js";
import { DETACHMENT_DARK_FLOOR } from "./detachment_style.js";
import { sceneRasterBudget } from "./raster_budget.js";
import { canAllocateCanvas, releaseCanvas, reportCanvasFailure, resizeCanvasSurface } from "./canvas_memory.js";

// One GPU pass applies the same concentration response to the complete map,
// including decorative images and shortcut surfaces. The small field texture
// is sampled in world coordinates and interpolated continuously by the GPU.
export function createDetachmentMapRenderer() {
  let canvas, gl, program, sceneTexture, fieldTexture;
  let failed = false;
  const fieldSize = 128;
  const fieldPixels = new Float32Array(fieldSize * fieldSize);
  let fieldKey = "";
  let textureWidth = 0, textureHeight = 0;
  const budgetKey = {};

  function dispose() {
    if (gl && !gl.isContextLost()) {
      gl.deleteTexture(sceneTexture); gl.deleteTexture(fieldTexture); gl.deleteProgram(program);
      gl.getExtension('WEBGL_lose_context')?.loseContext();
    }
    releaseCanvas(canvas);
    canvas = gl = program = sceneTexture = fieldTexture = null;
    textureWidth = textureHeight = 0; fieldKey = '';
  }

  function initialize() {
    canvas = document.createElement("canvas");
    canvas.addEventListener('webglcontextlost', event => {
      event.preventDefault();
      if (canvas === event.target) { sceneRasterBudget.remove(budgetKey); reportCanvasFailure(); }
    });
    gl = canvas.getContext("webgl2", { alpha: true, premultipliedAlpha: true, antialias: false,
      depth: false, stencil: false, preserveDrawingBuffer: false });
    if (!gl) return false;
    function compile(type, source) {
      const shader = gl.createShader(type);
      gl.shaderSource(shader, source);
      gl.compileShader(shader);
      if (!gl.getShaderParameter(shader, gl.COMPILE_STATUS)) throw new Error(gl.getShaderInfoLog(shader));
      return shader;
    }
    program = gl.createProgram();
    const vertex = compile(gl.VERTEX_SHADER, `#version 300 es
      out vec2 uv;
      void main() {
        vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
        uv = p;
        gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
      }`);
    gl.attachShader(program, vertex);
    const fragment = compile(gl.FRAGMENT_SHADER, `#version 300 es
      precision highp float;
      in vec2 uv;
      uniform sampler2D scene;
      uniform sampler2D field;
      uniform float observer;
      out vec4 color;
      void main() {
        vec2 point = vec2(uv.x, 1.0 - uv.y);
        vec4 original = texture(scene, point);
        float e = clamp((texture(field, point).r + observer) * 0.5, 0.0, 1.0);
        vec3 rgb = original.rgb;
        float gray = dot(rgb, vec3(0.2126, 0.7152, 0.0722));
        rgb = mix(rgb, vec3(gray), min(1.0, e * 2.0));
        float high = max(0.0, (e - 0.5) * 2.0);
        rgb = clamp((rgb - 0.5) * (1.0 + high) + 0.5, 0.0, 1.0);
        float floorValue = high * ${DETACHMENT_DARK_FLOOR.toFixed(10)};
        rgb = floorValue + (1.0 - floorValue) * rgb;
        float opacity = e <= 0.5 ? 1.0 - 0.76 * e : mix(0.62, 1.0 / 3.0, high);
        float alpha = original.a * opacity;
        color = vec4(rgb * alpha, alpha);
      }`);
    gl.attachShader(program, fragment);
    gl.linkProgram(program);
    gl.deleteShader(vertex); gl.deleteShader(fragment);
    if (!gl.getProgramParameter(program, gl.LINK_STATUS)) throw new Error(gl.getProgramInfoLog(program));
    gl.useProgram(program);
    function texture(unit) {
      gl.activeTexture(gl.TEXTURE0 + unit);
      const result = gl.createTexture();
      gl.bindTexture(gl.TEXTURE_2D, result);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
      return result;
    }
    sceneTexture = texture(0);
    fieldTexture = texture(1);
    gl.texImage2D(gl.TEXTURE_2D, 0, gl.R16F, fieldSize, fieldSize, 0, gl.RED, gl.FLOAT, null);
    // R32F filtering requires an optional extension. R16F supports linear filtering.
    gl.uniform1i(gl.getUniformLocation(program, "scene"), 0);
    gl.uniform1i(gl.getUniformLocation(program, "field"), 1);
    return true;
  }

  return function draw(target, source, { field, observer = 0, camera, scale, width, height, shake = {} }) {
    if (!source?.width || !source.height) return;
    if (!observer && !field.isReady()) {
      sceneRasterBudget.remove(budgetKey);
      target.drawImage(source, 0, 0, width, height);
      return;
    }
    const sampleTime = performance.now();
    const sampleField = field.sampleVisual || field.sample;
    const bytes = source.width * source.height * 12 + fieldPixels.byteLength;
    if (gl && textureWidth && (textureWidth !== source.width || textureHeight !== source.height))
      sceneRasterBudget.remove(budgetKey);
    if (!canvas && !failed && canAllocateCanvas() && sceneRasterBudget.makeRoom(bytes)) {
      try { failed = !initialize(); } catch { failed = true; }
      if (failed) dispose();
    }
    if (canvas && gl) {
      if (!textureWidth) {
        // The color buffer, upload texture and browser presentation copy all
        // contribute to this pass. Eviction destroys the entire GL context.
        if (!sceneRasterBudget.store(budgetKey, bytes, dispose)) dispose();
      }
      if (gl) sceneRasterBudget.touch(budgetKey);
    }
    if (gl?.isContextLost()) { sceneRasterBudget.remove(budgetKey); reportCanvasFailure(); }
    if (!gl) {
      // Software fallback still evaluates the requested formula over screen
      // cells. It keeps the same small, bounded field sampling workload.
      const step = 48;
      for (let y = 0; y < height; y += step) for (let x = 0; x < width; x += step) {
        const concentration = field.isReady() ? sampleField(
          camera.x + (x + step / 2 - width / 2 - (shake.x || 0)) / scale,
          camera.y + (y + step / 2 - height / 2 - (shake.y || 0)) / scale, 0, sampleTime) : 0;
        const value = (concentration + observer) / 2;
        target.save();
        target.beginPath(); target.rect(x, y, step, step); target.clip();
        target.filter = detachmentFilter(value);
        target.globalAlpha *= detachmentOpacity(value);
        target.drawImage(source, 0, 0, width, height);
        target.restore();
      }
      return;
    }
    try {
    if (!resizeCanvasSurface(canvas, source.width, source.height)) { sceneRasterBudget.remove(budgetKey); return; }
    gl.viewport(0, 0, canvas.width, canvas.height);
    gl.useProgram(program);
    gl.activeTexture(gl.TEXTURE0);
    gl.bindTexture(gl.TEXTURE_2D, sceneTexture);
    gl.pixelStorei(gl.UNPACK_PREMULTIPLY_ALPHA_WEBGL, false);
    if (textureWidth !== source.width || textureHeight !== source.height) {
      gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, source);
      textureWidth = source.width; textureHeight = source.height;
    } else gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, gl.RGBA, gl.UNSIGNED_BYTE, source);
    if (gl.getError() !== gl.NO_ERROR) {
      sceneRasterBudget.remove(budgetKey); reportCanvasFailure();
      target.drawImage(source, 0, 0, width, height); return;
    }
    const key = [field.revision(), field.visualProgress?.(), camera.x, camera.y, width, height,
      scale, shake.x, shake.y].join(",");
    if (fieldKey !== key) {
      for (let y = 0; y < fieldSize; y++) for (let x = 0; x < fieldSize; x++) {
        const worldX = camera.x + ((x + .5) / fieldSize * width - width / 2 - (shake.x || 0)) / scale;
        const worldY = camera.y + ((y + .5) / fieldSize * height - height / 2 - (shake.y || 0)) / scale;
        fieldPixels[y * fieldSize + x] = field.isReady() ? sampleField(worldX, worldY, 0, sampleTime) : 0;
      }
      gl.activeTexture(gl.TEXTURE1);
      gl.bindTexture(gl.TEXTURE_2D, fieldTexture);
      gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, fieldSize, fieldSize, gl.RED, gl.FLOAT, fieldPixels);
      fieldKey = key;
    }
    gl.uniform1f(gl.getUniformLocation(program, "observer"), observer);
    gl.drawArrays(gl.TRIANGLES, 0, 3);
    if (gl.getError() !== gl.NO_ERROR) throw new Error('Map filter draw failed');
    target.drawImage(canvas, 0, 0, width, height);
    } catch {
      sceneRasterBudget.remove(budgetKey); reportCanvasFailure();
      if (source.width && source.height) target.drawImage(source,0,0,width,height);
    }
  };
}
