// Hitz Mod Studio: a player's own head (Heads/Heads.cmn) with his face texture (Heads/FacesComp.cmn), to turn
// around. Every head has the same vertices, triangles and uvs; the face and the hair share the one texture.
import * as THREE from './vendor/three.module.min.js';
import { OrbitControls } from './vendor/OrbitControls.js';

export class HeadViewer {
  // model: {positions, uvs, parts: {pface, phair}} (/api/head/model); faceUrl: his texture (/api/head/face.png)
  constructor(el, model, faceUrl) {
    this.el = el; el.headViewer = this;
    const R = this.renderer = new THREE.WebGLRenderer({ antialias: true, alpha: true });
    R.setPixelRatio(Math.min(window.devicePixelRatio || 1, 2));
    R.outputColorSpace = THREE.SRGBColorSpace; R.toneMapping = THREE.NoToneMapping;
    el.appendChild(R.domElement);
    this.scene = new THREE.Scene();
    this.camera = new THREE.PerspectiveCamera(24, 1, 0.05, 10);
    this.controls = new OrbitControls(this.camera, R.domElement);
    this.controls.enableDamping = true; this.controls.dampingFactor = 0.1; this.controls.enablePan = false;
    this.controls.minDistance = 0.45; this.controls.maxDistance = 2.2;
    // the texture carries its own shading (as in the game): mostly even light, a little from the front
    this.scene.add(new THREE.AmbientLight(0xffffff, 2.2));
    const key = new THREE.DirectionalLight(0xffffff, 0.9); key.position.set(-0.6, 0.8, -2); this.scene.add(key);

    const n = model.positions.length, pos = new Float32Array(n * 3), uv = new Float32Array(n * 2);
    model.positions.forEach((p, i) => { pos[3 * i] = p[0]; pos[3 * i + 1] = p[2]; pos[3 * i + 2] = -p[1]; });  // z-up -> y-up
    model.uvs.forEach((t, i) => { uv[2 * i] = t[0]; uv[2 * i + 1] = t[1]; });
    const tex = new THREE.TextureLoader().load(faceUrl);
    tex.flipY = false; tex.colorSpace = THREE.SRGBColorSpace; tex.anisotropy = 8;
    const mat = new THREE.MeshStandardMaterial({ map: tex, roughness: 0.9, metalness: 0, side: THREE.DoubleSide });
    this.group = new THREE.Group();
    const pa = new THREE.BufferAttribute(pos, 3), ua = new THREE.BufferAttribute(uv, 2);
    this.geoms = Object.values(model.parts).map(tris => {
      const g = new THREE.BufferGeometry();
      g.setAttribute('position', pa); g.setAttribute('uv', ua); g.setIndex(tris.flat()); g.computeVertexNormals();
      this.group.add(new THREE.Mesh(g, mat)); return g;
    });
    // centre it and turn the nose (the vertex nearest the layout's nose) to the camera's side (-z)
    let c = [0, 0, 0], nose = 0, best = 9;
    for (let i = 0; i < n; i++) {
      for (let k = 0; k < 3; k++) c[k] += pos[3 * i + k] / n;
      const d = (uv[2 * i] - 0.5) ** 2 + (uv[2 * i + 1] - 0.6) ** 2; if (d < best) { best = d; nose = i; }
    }
    const inner = new THREE.Group(); inner.add(this.group); this.group.position.set(-c[0], -c[1], -c[2]);
    inner.rotation.y = Math.PI - Math.atan2(pos[3 * nose] - c[0], pos[3 * nose + 2] - c[2]);
    this.scene.add(inner); this.mat = mat; this.tex = tex;
    this.view(0);
    this.ro = new ResizeObserver(() => this.resize()); this.ro.observe(el); this.resize();
    this.alive = true;
    const loop = () => { if (!this.alive) return; this.controls.update(); R.render(this.scene, this.camera); requestAnimationFrame(loop); };
    loop();
  }

  // degrees around the head from the front (0 front, 90 his left side, 180 back)
  view(deg) {
    const a = deg * Math.PI / 180, d = 0.95;
    this.camera.position.set(Math.sin(a) * d, 0.02, -Math.cos(a) * d);
    this.controls.target.set(0, 0, 0); this.controls.update();
  }

  resize() {
    const w = this.el.clientWidth || 1, hh = this.el.clientHeight || 1;
    this.renderer.setSize(w, hh, false); this.camera.aspect = w / hh; this.camera.updateProjectionMatrix();
    Object.assign(this.renderer.domElement.style, { width: '100%', height: '100%', display: 'block' });
  }

  dispose() {
    this.alive = false; this.ro.disconnect(); this.geoms.forEach(g => g.dispose()); this.mat.dispose(); this.tex.dispose();
    this.renderer.dispose(); this.renderer.domElement.remove();
  }
}
