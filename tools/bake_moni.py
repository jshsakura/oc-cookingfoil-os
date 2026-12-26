#!/usr/bin/env python3
"""Takes pictures of Moni, the cat of the sheepcat terminal, for the lock screen.

  bake_moni.py <folder of the 3D cat pages> <out folder>

Needs playwright. The pages are only read: the one that draws is made up here and never written there.
"""
import base64
import functools
import http.server
import pathlib
import sys
import threading

from playwright.sync_api import sync_playwright

# What is asked of the face: how far the eyes are shut and the mouth is open. Both are movements the page has.
SHOTS = {'open': (0, 0), 'half': (0.5, 0), 'shut': (1, 0), 'yawn_half': (0.5, 0.5), 'yawn': (1, 1)}
# How much of him the picture is wide, how far above the neck its middle is, and how far to his side.
HALF, LIFT, ASIDE = 1.0, 0.93, -0.026
# The drawing is the page's own and stays so. Only when it blinks and yawns is told from here.
ASK = ('face.paintArt(blink, talk,', 'face.paintArt(window.eyes ?? blink, window.mouth ?? talk,')
PAGE = '''<!doctype html><script type="importmap">{"imports":{"three":"./vendor/three-0.187.0/build/three.module.js",
"three/addons/":"./vendor/three-0.187.0/examples/jsm/"}}</script><script type="module">
import * as THREE from 'three';
import { CAT_LOOKS } from './looks.js';
import { weighCat, baseWeightOf } from './constitution.js';
import { createActor } from './actor.js';
import { loadMotion } from './motion.js';
import { preloadArtHeads } from './artHead.js';
import { createStage } from './stage.js';
const [motion] = await Promise.all([loadMotion(), preloadArtHeads()]);
const canvas = document.createElement('canvas');
const { renderer, scene } = createStage(canvas);
renderer.setPixelRatio(1);
renderer.setSize(1398, 1398, false);
scene.background = null;
window.bake = (half, lift, aside, eyes, mouth) => {
  const look = weighCat('moni', CAT_LOOKS.moni, baseWeightOf('moni'));
  const actor = createActor(look, motion, { pose: 'standing', expression: 'calm', outfit: { cap: true, necklace: false } });
  actor.root.traverse((node) => { node.frustumCulled = false; });
  scene.add(actor.root);
  let head = null;
  actor.root.traverse((node) => { if (node.isBone && /head/i.test(node.name)) head ??= node; });
  // The cat never stands quite still: take the moment its head is held the straightest.
  const turned = new THREE.Quaternion(), side = new THREE.Vector3();
  const lean = () => {
    actor.root.updateMatrixWorld(true);
    side.set(1, 0, 0).applyQuaternion(head.getWorldQuaternion(turned));
    return Math.abs(side.y) + Math.abs(side.z);
  };
  if (!window.moment) {
    let least = Infinity;
    for (let frame = 1; frame <= 120; frame += 1) {
      actor.update(frame / 30);
      const now = frame > 45 ? lean() : Infinity;
      if (now < least) [window.moment, least] = [frame, now];
    }
    scene.remove(actor.root);
    return window.bake(half, lift, aside, eyes, mouth);
  }
  // The face is drawn anew only when it changes, so it is changed and changed back just before.
  for (let frame = 1; frame <= window.moment; frame += 1) {
    if (frame === window.moment - 12) actor.setExpression('dizzy');
    if (frame === window.moment - 8) { [window.eyes, window.mouth] = [eyes, mouth]; actor.setExpression('calm'); }
    actor.update(frame / 30);
  }
  [window.eyes, window.mouth] = [undefined, undefined];
  // What is left of the lean is taken out by turning the whole cat.
  lean();
  actor.root.rotation.y += Math.atan2(side.z, side.x);
  lean();
  const roll = Math.atan2(side.y, side.x);
  const at = head.getWorldPosition(new THREE.Vector3());
  const camera = new THREE.OrthographicCamera(-half, half, half, -half, 0.1, 100);
  camera.layers.enableAll();
  camera.position.set(at.x + aside, at.y + lift, 30);
  camera.up.set(-Math.sin(roll), Math.cos(roll), 0);
  camera.lookAt(at.x + aside, at.y + lift, 0);
  renderer.setClearColor(0x000000, 0);
  renderer.render(scene, camera);
  const url = canvas.toDataURL('image/png');
  scene.remove(actor.root);
  return url;
};
window.ready = true;
</script>'''


class Quiet(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *_):
        pass


def give(code, route):
    route.fulfill(body=code, content_type='text/javascript')


def main():
    pages, out = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
    server = http.server.ThreadingHTTPServer(('127.0.0.1', 0), functools.partial(Quiet, directory=str(pages)))
    threading.Thread(target=server.serve_forever, daemon=True).start()
    with sync_playwright() as p:
        browser = p.chromium.launch(args=['--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader'])
        page = browser.new_page()
        page.on('pageerror', lambda e: print('page:', e, file=sys.stderr))
        page.route('**/__bake.html', lambda r: r.fulfill(body=PAGE, content_type='text/html'))
        code = (pages / 'cat.js').read_text()
        assert code.count(ASK[0]) == 1, ASK[0]
        page.route('**/cat.js*', functools.partial(give, code.replace(*ASK)))
        page.goto(f'http://127.0.0.1:{server.server_port}/__bake.html')
        page.wait_for_function('window.ready', timeout=120000)
        for name, (eyes, mouth) in SHOTS.items():
            url = page.evaluate('(all) => window.bake(...all)', [HALF, LIFT, ASIDE, eyes, mouth])
            (out / f'{name}.png').write_bytes(base64.b64decode(url.split(',')[1]))
        browser.close()


main()
