/* Render the supplied SVG artwork for Explorer's WIC image pipeline. */
const fs = require('fs');
const path = require('path');
const { Resvg } = require('@resvg/resvg-js');

const states = { default: 'color', hover: 'hover', pressed: 'pressed' };
for (const [state, source] of Object.entries(states))
{
    const svg = fs.readFileSync(path.join(__dirname, `reactos-start-${source}.svg`), 'utf8');
    const image = new Resvg(svg, {
        fitTo: { mode: 'width', value: 640 },
        font: { loadSystemFonts: false }
    }).render();
    fs.writeFileSync(path.join(__dirname, `${state}.png`), image.asPng());
}
