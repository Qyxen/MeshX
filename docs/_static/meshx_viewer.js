/* SPDX-License-Identifier: BSD-3-Clause */
(function () {
  "use strict";

  const VOL_PALETTE = [
    [0.29, 0.56, 0.89],
    [0.95, 0.55, 0.24],
    [0.18, 0.73, 0.53],
    [0.83, 0.36, 0.58],
    [0.58, 0.45, 0.86],
    [0.90, 0.76, 0.22],
    [0.24, 0.75, 0.83],
    [0.78, 0.43, 0.29],
  ];

  function mat4Mul(a, b) {
    const o = new Float32Array(16);
    for (let c = 0; c < 4; c++) {
      for (let r = 0; r < 4; r++) {
        o[c * 4 + r] =
          a[0 * 4 + r] * b[c * 4 + 0] +
          a[1 * 4 + r] * b[c * 4 + 1] +
          a[2 * 4 + r] * b[c * 4 + 2] +
          a[3 * 4 + r] * b[c * 4 + 3];
      }
    }
    return o;
  }

  function mat4Perspective(fovyRad, aspect, near, far) {
    const f = 1.0 / Math.tan(fovyRad * 0.5);
    const nf = 1.0 / (near - far);
    const o = new Float32Array(16);
    o[0] = f / aspect;
    o[5] = f;
    o[10] = (far + near) * nf;
    o[11] = -1;
    o[14] = 2 * far * near * nf;
    return o;
  }

  function mat4LookAt(eye, target, up) {
    let zx = eye[0] - target[0], zy = eye[1] - target[1], zz = eye[2] - target[2];
    let zl = Math.hypot(zx, zy, zz) || 1;
    zx /= zl; zy /= zl; zz /= zl;
    let xx = up[1] * zz - up[2] * zy;
    let xy = up[2] * zx - up[0] * zz;
    let xz = up[0] * zy - up[1] * zx;
    let xl = Math.hypot(xx, xy, xz) || 1;
    xx /= xl; xy /= xl; xz /= xl;
    const yx = zy * xz - zz * xy;
    const yy = zz * xx - zx * xz;
    const yz = zx * xy - zy * xx;
    return new Float32Array([
      xx, yx, zx, 0,
      xy, yy, zy, 0,
      xz, yz, zz, 0,
      -(xx * eye[0] + xy * eye[1] + xz * eye[2]),
      -(yx * eye[0] + yy * eye[1] + yz * eye[2]),
      -(zx * eye[0] + zy * eye[1] + zz * eye[2]),
      1,
    ]);
  }

  function compileShader(gl, type, src) {
    const sh = gl.createShader(type);
    gl.shaderSource(sh, src);
    gl.compileShader(sh);
    if (!gl.getShaderParameter(sh, gl.COMPILE_STATUS)) {
      console.error("MeshX shader error:", gl.getShaderInfoLog(sh));
      gl.deleteShader(sh);
      return null;
    }
    return sh;
  }

  function createProgram(gl, vsSrc, fsSrc) {
    const vs = compileShader(gl, gl.VERTEX_SHADER, vsSrc);
    const fs = compileShader(gl, gl.FRAGMENT_SHADER, fsSrc);
    if (!vs || !fs) return null;
    const prog = gl.createProgram();
    gl.attachShader(prog, vs);
    gl.attachShader(prog, fs);
    gl.linkProgram(prog);
    if (!gl.getProgramParameter(prog, gl.LINK_STATUS)) {
      console.error("MeshX link error:", gl.getProgramInfoLog(prog));
      return null;
    }
    return prog;
  }

  function hexToRgb01(hex) {
    const h = (hex || "#3b82f6").replace("#", "");
    const n = parseInt(h, 16);
    return [((n >> 16) & 255) / 255, ((n >> 8) & 255) / 255, (n & 255) / 255];
  }

  class MeshXViewer {
    constructor(el) {
      this.el = el;
      this.models = (el.dataset.models || "tokamak_sector").split(",").map((s) => s.trim()).filter(Boolean);
      this.baseUrl = el.dataset.baseUrl || "_static/models";
      this.mode = el.dataset.defaultMode || "edges"; // edges | shaded | wire | xray
      this.colorBy = "material"; // material | volume
      this.clipFrac = 1.0;
      this.yaw = 0.72;
      this.pitch = 0.42;
      this.distScale = 1.85;
      this.pan = [0, 0, 0];
      this.meshData = null;
      this.cache = new Map();
      this.gl = null;
      this.buildDOM();
      this.initGL();
      this.bindEvents();
      this.loadModel(this.models[0]);
    }

    buildDOM() {
      const modelOptions = this.models
        .map((m) => `<option value="${m}">${m.replace(/_/g, " ")}</option>`)
        .join("");
      this.el.innerHTML = `
        <div class="meshx-demo-card">
          <div class="meshx-toolbar">
            ${this.models.length > 1 ? `
              <div class="meshx-toolbar-group">
                <select class="meshx-select" data-role="model">${modelOptions}</select>
              </div>` : ""}
            <div class="meshx-toolbar-group">
              <button type="button" class="meshx-btn ${this.mode === "edges" ? "active" : ""}" data-mode="edges">Edges</button>
              <button type="button" class="meshx-btn ${this.mode === "shaded" ? "active" : ""}" data-mode="shaded">Shaded</button>
              <button type="button" class="meshx-btn ${this.mode === "wire" ? "active" : ""}" data-mode="wire">Wire</button>
              <button type="button" class="meshx-btn ${this.mode === "xray" ? "active" : ""}" data-mode="xray">X-Ray</button>
            </div>
            <div class="meshx-toolbar-group">
              <button type="button" class="meshx-btn active" data-color="material">Material</button>
              <button type="button" class="meshx-btn" data-color="volume">Volume</button>
            </div>
            <div class="meshx-toolbar-group">
              <button type="button" class="meshx-btn" data-view="iso">Iso</button>
              <button type="button" class="meshx-btn" data-view="front">Front</button>
              <button type="button" class="meshx-btn" data-view="top">Top</button>
              <button type="button" class="meshx-btn" data-view="fit">Fit</button>
            </div>
            <div class="meshx-toolbar-group">
              <label class="meshx-range-wrap">Z-Clip
                <input type="range" min="0.1" max="1.0" step="0.02" value="1.0" data-role="clip" />
              </label>
            </div>
          </div>
          <div class="meshx-stage">
            <canvas></canvas>
            <div class="meshx-hud-top">
              <span class="meshx-pill pass" data-role="status">Loading MeshX model...</span>
              <span class="meshx-pill" data-role="stats">0 vols | 0 tris</span>
            </div>
            <div class="meshx-hud-bottom">
              <div class="meshx-legend" data-role="legend"></div>
              <span class="meshx-hint">Drag: Orbit · Shift+Drag/Right: Pan · Scroll: Zoom</span>
            </div>
          </div>
          <pre class="meshx-log-box" data-role="log"></pre>
        </div>
      `;
      this.canvas = this.el.querySelector("canvas");
      this.statusEl = this.el.querySelector('[data-role="status"]');
      this.statsEl = this.el.querySelector('[data-role="stats"]');
      this.legendEl = this.el.querySelector('[data-role="legend"]');
      this.logEl = this.el.querySelector('[data-role="log"]');
    }

    initGL() {
      const gl = this.canvas.getContext("webgl", { antialias: true, alpha: true });
      if (!gl) return;
      this.gl = gl;

      const vsSrc = `
        attribute vec3 aPos;
        attribute vec3 aNorm;
        attribute vec3 aCol;
        uniform mat4 uMVP;
        uniform mat4 uMV;
        varying vec3 vNorm;
        varying vec3 vCol;
        varying float vWorldZ;
        void main() {
          gl_Position = uMVP * vec4(aPos, 1.0);
          vNorm = mat3(uMV) * aNorm;
          vCol = aCol;
          vWorldZ = aPos.z;
        }
      `;
      const fsSrc = `
        precision mediump float;
        varying vec3 vNorm;
        varying vec3 vCol;
        varying float vWorldZ;
        uniform float uClipZ;
        uniform float uAlpha;
        uniform int uUnlit;
        uniform vec3 uOverrideCol;
        void main() {
          if (vWorldZ > uClipZ) discard;
          if (uUnlit == 1) {
            gl_FragColor = vec4(uOverrideCol, uAlpha);
            return;
          }
          vec3 n = normalize(vNorm);
          if (!gl_FrontFacing) n = -n;
          vec3 l1 = normalize(vec3(0.45, 0.72, 0.55));
          vec3 l2 = normalize(vec3(-0.55, -0.35, 0.45));
          float diff = max(dot(n, l1), 0.0) * 0.68 + max(dot(n, l2), 0.0) * 0.24;
          vec3 h = normalize(l1 + vec3(0.0, 0.0, 1.0));
          float spec = pow(max(dot(n, h), 0.0), 32.0) * 0.22;
          vec3 col = vCol * (0.28 + diff) + vec3(spec);
          gl_FragColor = vec4(clamp(col, 0.0, 1.0), uAlpha);
        }
      `;
      this.prog = createProgram(gl, vsSrc, fsSrc);
      this.aPos = gl.getAttribLocation(this.prog, "aPos");
      this.aNorm = gl.getAttribLocation(this.prog, "aNorm");
      this.aCol = gl.getAttribLocation(this.prog, "aCol");
      this.uMVP = gl.getUniformLocation(this.prog, "uMVP");
      this.uMV = gl.getUniformLocation(this.prog, "uMV");
      this.uClipZ = gl.getUniformLocation(this.prog, "uClipZ");
      this.uAlpha = gl.getUniformLocation(this.prog, "uAlpha");
      this.uUnlit = gl.getUniformLocation(this.prog, "uUnlit");
      this.uOverrideCol = gl.getUniformLocation(this.prog, "uOverrideCol");

      this.triBuf = gl.createBuffer();
      this.edgeBuf = gl.createBuffer();
    }

    bindEvents() {
      const sel = this.el.querySelector('[data-role="model"]');
      if (sel) {
        sel.addEventListener("change", () => this.loadModel(sel.value));
      }
      this.el.querySelectorAll("[data-mode]").forEach((btn) => {
        btn.addEventListener("click", () => {
          this.mode = btn.dataset.mode;
          this.el.querySelectorAll("[data-mode]").forEach((b) => b.classList.toggle("active", b === btn));
          this.render();
        });
      });
      this.el.querySelectorAll("[data-color]").forEach((btn) => {
        btn.addEventListener("click", () => {
          this.colorBy = btn.dataset.color;
          this.el.querySelectorAll("[data-color]").forEach((b) => b.classList.toggle("active", b === btn));
          if (this.meshData) {
            this.uploadBuffers(this.meshData);
            this.renderLegend(this.meshData);
            this.render();
          }
        });
      });
      this.el.querySelectorAll("[data-view]").forEach((btn) => {
        btn.addEventListener("click", () => {
          const v = btn.dataset.view;
          if (v === "iso") { this.yaw = 0.72; this.pitch = 0.42; }
          else if (v === "front") { this.yaw = 0.0; this.pitch = 0.04; }
          else if (v === "top") { this.yaw = 0.0; this.pitch = 1.48; }
          else if (v === "fit") { this.pan = [0, 0, 0]; this.distScale = 1.85; }
          this.render();
        });
      });
      const clip = this.el.querySelector('[data-role="clip"]');
      if (clip) {
        clip.addEventListener("input", () => {
          this.clipFrac = parseFloat(clip.value);
          this.render();
        });
      }

      let dragMode = null;
      let lastX = 0, lastY = 0;
      this.canvas.addEventListener("contextmenu", (e) => e.preventDefault());
      this.canvas.addEventListener("mousedown", (e) => {
        dragMode = (e.button === 2 || e.shiftKey) ? "pan" : "orbit";
        lastX = e.clientX;
        lastY = e.clientY;
      });
      window.addEventListener("mouseup", () => { dragMode = null; });
      window.addEventListener("mousemove", (e) => {
        if (!dragMode) return;
        const dx = e.clientX - lastX;
        const dy = e.clientY - lastY;
        lastX = e.clientX;
        lastY = e.clientY;
        if (dragMode === "orbit") {
          this.yaw -= dx * 0.008;
          this.pitch = Math.max(-1.52, Math.min(1.52, this.pitch + dy * 0.008));
        } else if (this.meshData) {
          const diag = this.meshData.diag || 10;
          const k = diag * 0.0018 * this.distScale;
          this.pan[0] -= dx * k * Math.cos(this.yaw);
          this.pan[1] -= dx * k * Math.sin(this.yaw);
          this.pan[2] += dy * k;
        }
        this.render();
      });
      this.canvas.addEventListener("wheel", (e) => {
        e.preventDefault();
        const factor = e.deltaY > 0 ? 1.12 : 0.89;
        this.distScale = Math.max(0.45, Math.min(8.0, this.distScale * factor));
        this.render();
      }, { passive: false });
      window.addEventListener("resize", () => this.render());
    }

    async loadModel(name) {
      try {
        let data = this.cache.get(name);
        if (!data) {
          const resp = await fetch(`${this.baseUrl}/${name}.json`);
          if (!resp.ok) throw new Error(`HTTP ${resp.status}`);
          data = await resp.json();
          this.cache.set(name, data);
        }
        this.meshData = data;
        this.pan = [0, 0, 0];
        this.distScale = 1.85;
        this.uploadBuffers(data);
        this.renderLegend(data);
        const rep = data.verify || {};
        this.statusEl.textContent = rep.watertight
          ? `Watertight: PASS · Open Edges: ${rep.open_edges || 0} · Ray Leaks: ${rep.ray_leaks || 0}`
          : `Inspecting MeshX Model`;
        this.statsEl.textContent = `${rep.volumes || data.volumes.length} vols | ${rep.surfaces || "?"} surfs | ${data.tris.length / 3} tris`;
        this.logEl.textContent = data.cli_log || "";
        this.render();
      } catch (err) {
        this.statusEl.textContent = `Viewer load note: ${err.message}`;
      }
    }

    renderLegend(data) {
      this.legendEl.innerHTML = data.volumes
        .map((v, idx) => {
          const rgb = this.colorBy === "material"
            ? v.color
            : (() => {
                const c = VOL_PALETTE[idx % VOL_PALETTE.length];
                return `rgb(${Math.round(c[0]*255)},${Math.round(c[1]*255)},${Math.round(c[2]*255)})`;
              })();
          return `<span class="meshx-legend-item"><span class="meshx-swatch" style="background:${rgb}"></span>${v.name} (${v.material || "unassigned"})</span>`;
        })
        .join("");
    }

    uploadBuffers(data) {
      if (!this.gl) return;
      const gl = this.gl;
      const nodes = data.nodes;
      const tris = data.tris;
      const triVols = data.tri_vols;
      const volColorMap = new Map();
      data.volumes.forEach((v, idx) => {
        volColorMap.set(v.id, this.colorBy === "material" ? hexToRgb01(v.color) : VOL_PALETTE[idx % VOL_PALETTE.length]);
      });

      const nTris = tris.length / 3;
      const triVerts = new Float32Array(nTris * 3 * 9);
      const edgeVerts = new Float32Array(nTris * 6 * 9);

      for (let t = 0; t < nTris; t++) {
        const i0 = tris[t * 3], i1 = tris[t * 3 + 1], i2 = tris[t * 3 + 2];
        const p0 = [nodes[i0 * 3], nodes[i0 * 3 + 1], nodes[i0 * 3 + 2]];
        const p1 = [nodes[i1 * 3], nodes[i1 * 3 + 1], nodes[i1 * 3 + 2]];
        const p2 = [nodes[i2 * 3], nodes[i2 * 3 + 1], nodes[i2 * 3 + 2]];

        const ux = p1[0] - p0[0], uy = p1[1] - p0[1], uz = p1[2] - p0[2];
        const vx = p2[0] - p0[0], vy = p2[1] - p0[1], vz = p2[2] - p0[2];
        let nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
        const nl = Math.hypot(nx, ny, nz) || 1;
        nx /= nl; ny /= nl; nz /= nl;

        const col = volColorMap.get(triVols[t]) || [0.4, 0.65, 0.9];
        const pts = [p0, p1, p2];
        for (let k = 0; k < 3; k++) {
          const base = (t * 3 + k) * 9;
          triVerts[base] = pts[k][0]; triVerts[base + 1] = pts[k][1]; triVerts[base + 2] = pts[k][2];
          triVerts[base + 3] = nx; triVerts[base + 4] = ny; triVerts[base + 5] = nz;
          triVerts[base + 6] = col[0]; triVerts[base + 7] = col[1]; triVerts[base + 8] = col[2];
        }
        const pairs = [[p0, p1], [p1, p2], [p2, p0]];
        for (let e = 0; e < 3; e++) {
          for (let end = 0; end < 2; end++) {
            const eb = (t * 6 + e * 2 + end) * 9;
            const pt = pairs[e][end];
            edgeVerts[eb] = pt[0]; edgeVerts[eb + 1] = pt[1]; edgeVerts[eb + 2] = pt[2];
            edgeVerts[eb + 3] = nx; edgeVerts[eb + 4] = ny; edgeVerts[eb + 5] = nz;
            edgeVerts[eb + 6] = 0.06; edgeVerts[eb + 7] = 0.09; edgeVerts[eb + 8] = 0.14;
          }
        }
      }

      this.triVertCount = nTris * 3;
      this.edgeVertCount = nTris * 6;
      gl.bindBuffer(gl.ARRAY_BUFFER, this.triBuf);
      gl.bufferData(gl.ARRAY_BUFFER, triVerts, gl.STATIC_DRAW);
      gl.bindBuffer(gl.ARRAY_BUFFER, this.edgeBuf);
      gl.bufferData(gl.ARRAY_BUFFER, edgeVerts, gl.STATIC_DRAW);
    }

    render() {
      const gl = this.gl;
      if (!gl || !this.meshData) return;
      const dpr = window.devicePixelRatio || 1;
      const w = Math.max(1, Math.floor(this.canvas.clientWidth * dpr));
      const h = Math.max(1, Math.floor(this.canvas.clientHeight * dpr));
      if (this.canvas.width !== w || this.canvas.height !== h) {
        this.canvas.width = w;
        this.canvas.height = h;
      }
      gl.viewport(0, 0, w, h);
      gl.clearColor(0, 0, 0, 0);
      gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);

      const c = this.meshData.center;
      const target = [c[0] + this.pan[0], c[1] + this.pan[1], c[2] + this.pan[2]];
      const dist = (this.meshData.diag || 10) * this.distScale;
      const cp = Math.cos(this.pitch), sp = Math.sin(this.pitch);
      const eye = [
        target[0] + dist * cp * Math.cos(this.yaw),
        target[1] + dist * cp * Math.sin(this.yaw),
        target[2] + dist * sp,
      ];
      const mv = mat4LookAt(eye, target, [0, 0, 1]);
      const proj = mat4Perspective(0.68, w / h, Math.max(0.01, dist * 0.01), dist * 20);
      const mvp = mat4Mul(proj, mv);

      const zmin = this.meshData.zmin, zmax = this.meshData.zmax;
      const clipZ = zmin + (zmax - zmin) * this.clipFrac + 1e-4;

      gl.useProgram(this.prog);
      gl.uniformMatrix4fv(this.uMVP, false, mvp);
      gl.uniformMatrix4fv(this.uMV, false, mv);
      gl.uniform1f(this.uClipZ, clipZ);

      const bindAttribs = (buf) => {
        gl.bindBuffer(gl.ARRAY_BUFFER, buf);
        gl.enableVertexAttribArray(this.aPos);
        gl.vertexAttribPointer(this.aPos, 3, gl.FLOAT, false, 36, 0);
        gl.enableVertexAttribArray(this.aNorm);
        gl.vertexAttribPointer(this.aNorm, 3, gl.FLOAT, false, 36, 12);
        gl.enableVertexAttribArray(this.aCol);
        gl.vertexAttribPointer(this.aCol, 3, gl.FLOAT, false, 36, 24);
      };

      gl.enable(gl.DEPTH_TEST);
      if (this.mode !== "wire") {
        bindAttribs(this.triBuf);
        gl.uniform1i(this.uUnlit, 0);
        if (this.mode === "xray") {
          gl.enable(gl.BLEND);
          gl.blendFunc(gl.SRC_ALPHA, gl.ONE_MINUS_SRC_ALPHA);
          gl.depthMask(false);
          gl.uniform1f(this.uAlpha, 0.34);
        } else {
          gl.disable(gl.BLEND);
          gl.depthMask(true);
          gl.uniform1f(this.uAlpha, 1.0);
          if (this.mode === "edges") {
            gl.enable(gl.POLYGON_OFFSET_FILL);
            gl.polygonOffset(1.5, 1.5);
          }
        }
        gl.drawArrays(gl.TRIANGLES, 0, this.triVertCount);
        gl.disable(gl.POLYGON_OFFSET_FILL);
        gl.depthMask(true);
        gl.disable(gl.BLEND);
      }

      if (this.mode === "edges" || this.mode === "wire") {
        bindAttribs(this.edgeBuf);
        gl.enable(gl.BLEND);
        gl.blendFunc(gl.SRC_ALPHA, gl.ONE_MINUS_SRC_ALPHA);
        gl.uniform1i(this.uUnlit, 1);
        if (this.mode === "wire") {
          gl.uniform3f(this.uOverrideCol, 0.92, 0.96, 1.0);
          gl.uniform1f(this.uAlpha, 0.88);
        } else {
          gl.uniform3f(this.uOverrideCol, 0.05, 0.08, 0.14);
          gl.uniform1f(this.uAlpha, 0.36);
        }
        gl.drawArrays(gl.LINES, 0, this.edgeVertCount);
        gl.disable(gl.BLEND);
      }
    }
  }

  document.addEventListener("DOMContentLoaded", () => {
    document.querySelectorAll("[data-meshx-viewer]").forEach((el) => new MeshXViewer(el));
  });
})();
