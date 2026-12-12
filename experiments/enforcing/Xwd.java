// SPDX-License-Identifier: GPL-3.0-only
package dev.ayaoriqa;

import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.IntBuffer;

// Kept Android-independent for byte-order and capture regression tests.
final class Xwd {
    // Accept only the fixed, bounded lab profiles, not dimensions from
    // an untrusted frame or a potentially misbehaving plug-in.
    static final Xwd SYNTH=new Xwd(640,480), DEXED=new Xwd(1024,768);
    final int W,H;
    private Xwd(int width,int height) { W=width; H=height; }

    // Geometry is shared by the tap producer and consumer. Reject taps
    // in the letterbox before rounding to the nearest X11 pixel.
    final class Viewport {
        final float scale,left,top;
        private final int width,height;
        Viewport(int width,int height) {
            if(width<=0 || height<=0) throw new IllegalArgumentException("empty viewport");
            this.width=width;
            this.height=height;
            scale=Math.min(width/(float)W,height/(float)H);
            left=(width-W*scale)/2;
            top=(height-H*scale)/2;
        }
        private int desktop(float pos,float base,int pixels) {
            if(!(pos>=base && pos<base+scale*pixels)) return -1;
            return Math.min(pixels-1,Math.round((pos-base)/scale));
        }
        int desktopX(float x) { return desktop(x,left,W); }
        int desktopY(float y) { return desktop(y,top,H); }
        int viewX(int x) { return Math.min(width-1,Math.round(left+x*scale)); }
        int viewY(int y) { return Math.min(height-1,Math.round(top+y*scale)); }
    }

    // A single, continuous tap in one viewport. Never turn the end of
    // a drag, pinch, cancellation or relayout into a new click.
    final class Contact {
        private Viewport viewport;
        private int pointer;
        private float startX,startY,slopSquared;

        void cancel() { viewport=null; }

        boolean begin(int id,float x,float y,int width,int height,int slop) {
            cancel();
            if(width<=0 || height<=0 || id<0 || slop<0) return false;
            Viewport v=new Viewport(width,height);
            if(v.desktopX(x)<0 || v.desktopY(y)<0) return false;
            viewport=v;
            pointer=id;
            startX=x;
            startY=y;
            slopSquared=(float)slop*slop;
            return true;
        }

        boolean move(int id,float x,float y,int width,int height) {
            if(viewport==null) return false;
            float dx=x-startX,dy=y-startY;
            if(id!=pointer || width!=viewport.width || height!=viewport.height ||
                    !(dx*dx+dy*dy<=slopSquared) || viewport.desktopX(x)<0 || viewport.desktopY(y)<0) {
                cancel();
                return false;
            }
            return true;
        }

        int[] release(int id,float x,float y,int width,int height) {
            if(!move(id,x,y,width,height)) return null;
            int[] pt={viewport.desktopX(x),viewport.desktopY(y)};
            cancel();
            return pt;
        }
    }

    // XWD file header is big endian; Xvfb's 24-bit TrueColor pixels are
    // stored in 32-bit little-endian words on the ARM64 guest.
    int[] decode(byte[] bytes) throws IOException {
        ByteBuffer data=ByteBuffer.wrap(bytes);
        if(data.remaining()<100 || data.getInt(4)!=7 || data.getInt(8)!=2 ||
           data.getInt(12)!=24 || data.getInt(16)!=W || data.getInt(20)!=H ||
           data.getInt(28)!=0 || data.getInt(44)!=32 || data.getInt(48)!=W*4)
            throw new IOException("unsupported XWD header");
        int header=data.getInt(0), colors=data.getInt(76);
        if (header<100 || header>4096 || colors<0 || colors>65536)
            throw new IOException("XWD offsets");
        int offset=header+12*colors;
        if(offset<100 || offset>bytes.length-W*H*4)
            throw new IOException("XWD length");
        int r=data.getInt(56), g=data.getInt(60), b=data.getInt(64);
        if(g!=0xff00 || !((r==0xff0000 && b==255)||(b==0xff0000 && r==255)))
            throw new IOException("XWD masks");
        data.position(offset);
        int[] pixels=new int[W*H];
        data.order(ByteOrder.LITTLE_ENDIAN).asIntBuffer().get(pixels);
        for(int i=0;i<pixels.length;i++) {
            int v=pixels[i];
            if (r==255) v=(v&255)<<16 | (v&0xff00) | ((v>>16)&255);
            pixels[i]=v|0xff000000;
        }
        return pixels;
    }

    // Compare the visible client against a top-down 32-bit Win32 BitBlt
    // of the same view. Small differences such as cursor pixels or a
    // blinking activity LED are acceptable. A decorated desktop isn't.
    int compare(int[] rgb,byte[] bmp,int x,int y) throws IOException {
        if(rgb.length!=W*H || bmp.length<54) throw new IOException("incomplete frame");
        ByteBuffer data=ByteBuffer.wrap(bmp).order(ByteOrder.LITTLE_ENDIAN);
        int width=data.getInt(18),height=-data.getInt(22);
        if(data.getShort(0)!=0x4d42 || data.getInt(2)!=bmp.length || data.getInt(10)!=54 ||
           data.getInt(14)!=40 || data.getShort(26)!=1 || data.getShort(28)!=32 ||
           data.getInt(30)!=0 || width<100 || height<100 || width>W || height>H ||
           bmp.length!=54+4*width*height || x<0 || y<0 || x>W-width || y>H-height)
            throw new IOException("unsupported or clipped Win32 client");
        data.position(54);
        IntBuffer expected=data.asIntBuffer();
        int matched=0;
        for(int row=0;row<height;row++) {
            int offset=(y+row)*W+x;
            for(int col=0;col<width;col++)
                if(((rgb[offset+col]^expected.get())&0xffffff)==0) matched++;
        }
        if(matched*100<98*width*height)
            throw new IOException("Win32 and X11 differ: "+matched+"/"+(width*height));
        return matched;
    }
    int delta(int[] a,int[] b,int x,int y) throws IOException {
        if(a.length!=W*H || b.length!=W*H || x<11 || y<9 || x>W-9 || y>H-10)
            throw new IOException("checkbox bounds");
        int changes=0;
        for(int j=y-9;j<y+10;j++) for(int i=x-11;i<x+9;i++)
            if(a[j*W+i]!=b[j*W+i]) changes++;
        return changes;
    }
}
