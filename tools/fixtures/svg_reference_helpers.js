// Browser QA oracle. Only the comparison image is painted by the browser's SVG renderer.
export function stripLivePetalLabel(source) {
  const root = new DOMParser().parseFromString(source, 'image/svg+xml').documentElement;
  root.querySelectorAll('text').forEach(node => node.remove());
  const paths = [...root.querySelectorAll('path')];
  for (let i = 0; i < paths.length - 1; i++) {
    const outline = paths[i], fill = paths[i + 1];
    if (/^#(?:000|000000)$/i.test(outline.getAttribute('stroke')) &&
        (!outline.hasAttribute('fill') || outline.getAttribute('fill') === 'none') &&
        Number(outline.getAttribute('stroke-width')) >= 1.5 &&
        /^#(?:fff|ffffff)$/i.test(fill.getAttribute('fill')) && outline.getAttribute('d') === fill.getAttribute('d')) {
      outline.remove(); fill.remove(); i++;
    }
  }
  return new XMLSerializer().serializeToString(root);
}

export function cleanNativeMobSvg(source) {
  const root = new DOMParser().parseFromString(stripLivePetalLabel(source), 'image/svg+xml').documentElement;
  for (const clip of root.querySelectorAll('clipPath')) {
    const rect = clip.querySelector(':scope > rect');
    if (!rect || Math.abs(Number(rect.getAttribute('x')) - 9.167) > .01 ||
        Math.abs(Number(rect.getAttribute('width')) - 91.667) > .01 ||
        Math.abs(Number(rect.getAttribute('height')) - 91.667) > .01) continue;
    for (const node of root.querySelectorAll('[clip-path]')) {
      if (node.getAttribute('clip-path') === 'url(#' + clip.id + ')') node.removeAttribute('clip-path');
    }
    clip.remove();
  }
  return new XMLSerializer().serializeToString(root);
}

export function centerPetalArtSvg(source) {
  const root = document.importNode(new DOMParser().parseFromString(source, 'image/svg+xml').documentElement, true);
  const host = document.createElement('div');
  host.style.cssText = 'visibility:hidden;position:absolute';
  host.append(root); document.body.append(host);
  try {
    const {x,y,width,height} = root.getBBox(), side = Math.max(width,height) * 1.08;
    if (side > 0) root.setAttribute('viewBox', [x+(width-side)/2,y+(height-side)/2,side,side].join(' '));
    return new XMLSerializer().serializeToString(root);
  } finally { host.remove(); }
}

export function extractBandageOverlaySvg(source) {
  const root = new DOMParser().parseFromString(stripLivePetalLabel(source), 'image/svg+xml').documentElement;
  for (const node of root.querySelectorAll('path[fill-opacity]')) node.remove();
  return new XMLSerializer().serializeToString(root);
}

export async function loadReferenceImage(src, transform = text => text) {
  const response = await fetch(src);
  if (!response.ok) throw new Error('Missing reference: ' + src);
  const url = URL.createObjectURL(new Blob([transform(await response.text())], {type:'image/svg+xml'}));
  try {
    const image = new Image(); image.src = url; await image.decode(); return image;
  } finally { URL.revokeObjectURL(url); }
}
