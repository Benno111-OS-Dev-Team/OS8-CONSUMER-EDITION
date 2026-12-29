#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
BRAND=media/graphics/branding
LOGO="$BRAND/os8-logo.png"
FONT="${OS8_BRAND_FONT:-/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf}"
REG="${OS8_BRAND_REGULAR:-/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf}"
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT HUP INT TERM
banner() {
    magick -size 1200x400 "xc:$1" \( "$LOGO" -resize 240x240 \) -geometry +270+100 -composite -font "$FONT" -pointsize 150 -fill "$2" -gravity northwest -annotate +558+78 'OS 8' -font "$REG" -pointsize 29 -fill "$3" -annotate +566+262 'CONSUMER EDITION' -strip "PNG32:$4"
}
banner '#101c30' '#ffffff' '#b9c9df' "$BRAND/os8-banner-dark.png"
banner '#f4f7fb' '#101c30' '#495a70' "$BRAND/os8-banner-light.png"
for mode in dark light; do
    color='#ffffff'
    [ "$mode" = dark ] || color='#101c30'
    magick -size 840x260 xc:none \( "$LOGO" -resize 205x205 \) -geometry +54+44 -composite -font "$FONT" -pointsize 147 -fill "$color" -gravity northwest -annotate +302+30 'OS 8' -strip "PNG32:$BRAND/os8-wordmark-$mode.png"
done
# Windows resources preserve their original bitmap dimensions and color depths.
magick -size 320x159 xc:none \( "$LOGO" -resize 100x100 \) -geometry +26+38 -composite -font "$FONT" -pointsize 68 -stroke '#101c30' -strokewidth 1.4 -fill white -gravity northwest -annotate +139+33 'OS 8' +stroke -strip "PNG32:$TMP/system.png"
magick "$TMP/system.png" -alpha off -type TrueColor -depth 8 "BMP3:$TMP/color.bmp"
magick "$TMP/system.png" -alpha extract -depth 8 "GRAY:$TMP/mask.raw"
node -e 'const fs=require("fs"),r=fs.readFileSync(process.argv[1]),w=320,h=159,b=Buffer.alloc(1078+w*h);b.write("BM");b.writeUInt32LE(b.length,2);b.writeUInt32LE(1078,10);b.writeUInt32LE(40,14);b.writeInt32LE(w,18);b.writeInt32LE(h,22);b.writeUInt16LE(1,26);b.writeUInt16LE(8,28);b.writeUInt32LE(w*h,34);b.writeUInt32LE(256,46);for(let i=0;i<256;i++)b.fill(i,54+i*4,57+i*4);for(let y=0;y<h;y++)r.copy(b,1078+(h-y-1)*w,y*w,(y+1)*w);fs.writeFileSync(process.argv[2],b)' "$TMP/mask.raw" "$TMP/mask.bmp"
cp "$TMP/color.bmp" dll/cpl/sysdm/resources/rosbitmap.bmp
cp "$TMP/mask.bmp" dll/cpl/sysdm/resources/rosbitmap_mask.bmp
cp "$TMP/color.bmp" base/system/userinit/res/rosbitmap.bmp
cp "$TMP/mask.bmp" base/system/userinit/res/rosbitmap_mask.bmp
# The source is self-contained, so the existing resvg renderer can regenerate it.
svg_image() {
    printf '<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" width="%s" height="%s" viewBox="0 0 %s %s" role="img"><title>OS 8</title><image width="%s" height="%s" xlink:href="data:image/png;base64,' "$2" "$3" "$2" "$3" "$2" "$3"
    base64 -w0 "$1"
    printf '"/></svg>\n'
}
svg_image "$TMP/system.png" 320 159 > dll/cpl/sysdm/resources/reactos-banner.svg
svg_image "$LOGO" 862 720 > "$BRAND/os8-mark.svg"
# Start button uses the same logo scale and canvas in each state.
for state in default hover pressed; do
    color=none
    file=color
    case "$state" in
        hover) color='#c9dfff80'; file=hover;;
        pressed) color='#5c7ba8a0'; file=pressed;;
    esac
    magick -size 640x640 xc:none -fill "$color" -draw 'roundrectangle 20,20 619,619 130,130' \( "$LOGO" -resize 490x490 \) -gravity center -composite -strip "PNG32:media/graphics/start-button/$state.png"
    svg_image "media/graphics/start-button/$state.png" 640 640 > "media/graphics/start-button/reactos-start-$file.svg"
done
# The boot UI expects exactly 48×42 premultiplied RGBA bytes.
magick "$LOGO" -resize 48x42 -background none -gravity center -extent 48x42 -depth 8 "RGBA:$TMP/logo.rgba"
node -e 'const fs=require("fs"), b=fs.readFileSync(process.argv[1]);for(let i=0;i<b.length;i+=4){for(let c=0;c<3;c++)b[i+c]=Math.round(b[i+c]*b[i+3]/255)}fs.writeFileSync(process.argv[2],b)' "$TMP/logo.rgba" bootloader/gui/assets/logo.rgba
magick "$LOGO" -resize 256x256 -background none -gravity center -extent 256x256 -define icon:auto-resize=256,128,96,64,48,40,32,24,20,16 base/setup/libernt/res/libernt.ico
# Setup wizard and About header banners.
magick -size 164x400 xc:'#101c30' \( "$LOGO" -resize 90x90 \) -geometry +37+45 -composite -font "$FONT" -pointsize 27 -fill white -gravity northwest -annotate +43+163 'OS 8' -strip -type TrueColor "BMP3:base/setup/libernt/res/watermark.bmp"
for p in dll/cpl/appwiz/resources/watermark.bmp dll/cpl/hdwwiz/resources/watermark.bmp dll/win32/newdev/resources/watermark.bmp; do
    magick base/setup/libernt/res/watermark.bmp -colors 256 -type Palette -depth 8 -compress none "BMP3:$p"
done
magick -size 413x72 xc:'#101c30' \( "$LOGO" -resize 60x60 \) -geometry +24+11 -composite -font "$FONT" -pointsize 42 -fill white -gravity northwest -annotate +103+6 'OS 8' -strip -type TrueColor "BMP3:dll/win32/shell32/res/bitmaps/aboutbanner.bmp"
cp dll/win32/shell32/res/bitmaps/aboutbanner.bmp dll/win32/syssetup/resources/reactos.bmp
# Centered kernel boot mark (32-bit BGRA BMP with a black canvas).
magick "$LOGO" -trim +repage -resize 216x180 -background black -gravity center -extent 216x180 -alpha remove -alpha set -channel A -evaluate set 100% +channel -define bmp:format=bmp5 -type TrueColorAlpha "BMP:ntos/inbv/resources/reactos_logo.bmp"
magick ntos/inbv/resources/reactos_logo.bmp -alpha set -channel A -evaluate set 100% +channel -depth 8 "RGBA:bootloader/gui/assets/startup-logo.rgba"

# Legacy VGA boot logo uses the existing 16-color BMP resource format.
magick -size 190x224 xc:black \( "$LOGO" -resize 145x145 \) -geometry +22+18 -composite -font "$FONT" -pointsize 38 -fill white -gravity northwest -annotate +43+155 'OS 8' -depth 8 "RGB:$TMP/legacy.rgb"
node -e 'const fs=require("fs"),r=fs.readFileSync(process.argv[1]),w=190,h=224,p=[[0,0,0],[128,0,0],[0,128,0],[128,128,0],[0,0,128],[128,0,128],[0,128,128],[192,192,192],[128,128,128],[255,0,0],[0,255,0],[255,255,0],[0,0,255],[255,0,255],[0,255,255],[255,255,255]],stride=Math.ceil(w/8)*4,b=Buffer.alloc(118+stride*h);b.write("BM");b.writeUInt32LE(b.length,2);b.writeUInt32LE(118,10);b.writeUInt32LE(40,14);b.writeInt32LE(w,18);b.writeInt32LE(h,22);b.writeUInt16LE(1,26);b.writeUInt16LE(4,28);b.writeUInt32LE(stride*h,34);b.writeUInt32LE(16,46);p.forEach((v,i)=>{b[54+i*4]=v[2];b[55+i*4]=v[1];b[56+i*4]=v[0]});for(let y=0;y<h;y++)for(let x=0;x<w;x++){let q=(y*w+x)*3,n=0,best=Infinity;for(let i=0;i<16;i++){let d=p[i].reduce((a,v,c)=>a+(v-r[q+c])**2,0);if(d<best){best=d;n=i}}let pos=118+(h-y-1)*stride+(x>>1);b[pos]|=n<<(x%2?0:4)}fs.writeFileSync(process.argv[2],b)' "$TMP/legacy.rgb" ntos/inbv/resources/logo.bmp
