// SPDX-License-Identifier: GPL-3.0-only
package dev.ayaoriqa;

import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.file.Files;
import java.nio.file.Paths;

final class XwdTest {
    interface Checked { void run() throws IOException; }
    static void reject(Checked r) throws Exception {
        try { r.run(); } catch(IOException expected) { return; }
        throw new AssertionError("invalid test input accepted");
    }
    static void require(boolean ok) {
        if(!ok) throw new AssertionError();
    }
    static byte[] surface(Xwd screen,byte[] client,int x,int y,boolean reversed) {
        int w=screen.W,h=screen.H;
        int offset=112+256*12;
        ByteBuffer image=ByteBuffer.allocate(offset+w*h*4);
        image.putInt(0,112).putInt(4,7).putInt(8,2).putInt(12,24).putInt(16,w).putInt(20,h)
            .putInt(44,32).putInt(48,w*4).putInt(56,reversed?255:0xff0000).putInt(60,0xff00)
            .putInt(64,reversed?0xff0000:255).putInt(76,256);
        ByteBuffer bmp=ByteBuffer.wrap(client).order(ByteOrder.LITTLE_ENDIAN);
        image.order(ByteOrder.LITTLE_ENDIAN);
        int width=bmp.getInt(18),height=-bmp.getInt(22);
        for(int j=0;j<height;j++) for(int i=0;i<width;i++) {
            int v=bmp.getInt(54+4*(width*j+i));
            if(reversed) v=(v&255)<<16 | (v&0xff00) | ((v>>16)&255);
            image.putInt(offset+4*((y+j)*w+x+i),v);
        }
        return image.array();
    }
    public static void main(String[] args) throws Exception {
        for(Xwd screen:new Xwd[]{Xwd.SYNTH,Xwd.DEXED}) {
            int x=screen==Xwd.SYNTH?36:286,y=screen==Xwd.SYNTH?355:551;
            for(int[] size:new int[][]{{480,800},{800,480},{1080,2214},{1920,1080}}) {
                Xwd.Viewport viewport=screen.new Viewport(size[0],size[1]);
                Xwd.Contact touch=screen.new Contact();
                int sx=viewport.viewX(x),sy=viewport.viewY(y),w=size[0],h=size[1];
                require(touch.release(1,sx,sy,w,h)==null);
                require(!touch.begin(1,viewport.left-.1f,sy,w,h,8));
                require(touch.begin(1,sx,sy,w,h,8));
                require(touch.move(1,sx+3,sy+4,w,h));
                int[] point=touch.release(1,sx,sy,w,h);
                require(point!=null && Math.abs(point[0]-x)<=1 && Math.abs(point[1]-y)<=1);
                require(touch.release(1,sx,sy,w,h)==null);
                for(int reason=0;reason<5;reason++) {
                    require(touch.begin(2,sx,sy,w,h,8));
                    if(reason==0) touch.cancel();
                    if(reason==1) require(!touch.move(3,sx,sy,w,h));
                    if(reason==2) require(!touch.move(2,sx,sy,h,w));
                    if(reason==3) require(!touch.move(2,sx+12,sy,w,h));
                    if(reason==4) require(!touch.move(2,sx,Float.NaN,w,h));
                    require(touch.release(2,sx,sy,w,h)==null);
                }
                require(Math.abs(viewport.desktopX(viewport.viewX(x))-x)<=1);
                require(Math.abs(viewport.desktopY(viewport.viewY(y))-y)<=1);
                require(viewport.desktopX(viewport.left-.1f)<0);
                require(viewport.desktopY(viewport.top-.1f)<0);
                require(viewport.desktopX(Float.NaN)<0 && viewport.desktopY(Float.POSITIVE_INFINITY)<0);
                require(viewport.desktopX(viewport.left+screen.W*viewport.scale)<0);
                require(viewport.desktopY(viewport.top+screen.H*viewport.scale)<0);
            }
        }
        ByteBuffer fixture=ByteBuffer.allocate(54+4*150*240).order(ByteOrder.LITTLE_ENDIAN);
        fixture.putShort(0,(short)0x4d42).putInt(2,fixture.capacity()).putInt(10,54).putInt(14,40)
            .putInt(18,150).putInt(22,-240).putShort(26,(short)1).putShort(28,(short)32);
        for(int n=0;n<150*240;n++) fixture.putInt(54+n*4,n*250375);
        byte[] bmp=fixture.array();
        for(Xwd screen:new Xwd[]{Xwd.SYNTH,Xwd.DEXED}) for(boolean reverse:new boolean[]{false,true}) {
            byte[] raw=surface(screen,bmp,35,34,reverse);
            Xwd other=screen==Xwd.SYNTH?Xwd.DEXED:Xwd.SYNTH;
            reject(()->other.decode(raw));
            int[] got=screen.decode(raw);
            require(screen.compare(got,bmp,35,34)==150*240);
            reject(()->screen.compare(got,bmp,36,34));
            reject(()->screen.compare(got,bmp,Integer.MAX_VALUE,34));
            reject(()->screen.compare(got,new byte[53],0,0));
            reject(()->screen.delta(got,got,0,0));
            require(screen.delta(got,got,70,80)==0);
            ByteBuffer.wrap(raw).putInt(76,Integer.MAX_VALUE);
            reject(()->screen.decode(raw));
        }
        reject(()->Xwd.SYNTH.decode(new byte[8]));
        if(args.length==2) {
            byte[] a=Files.readAllBytes(Paths.get(args[0])),b=Files.readAllBytes(Paths.get(args[1]));
            boolean dexed=ByteBuffer.wrap(a).order(ByteOrder.LITTLE_ENDIAN).getInt(18)==866;
            Xwd screen=dexed?Xwd.DEXED:Xwd.SYNTH;
            int[] aa=screen.decode(surface(screen,a,28,51,false)),bb=screen.decode(surface(screen,b,28,51,true));
            int total=dexed?866*674:380*420;
            require(screen.compare(aa,a,28,51)==total && screen.compare(bb,b,28,51)==total);
            int changed=screen.delta(aa,bb,dexed?303:53,dexed?565:369);
            require(changed>=6);
            System.out.println("Windows capture roundtrip OK, changed checkbox pixels="+changed);
        }
        System.out.println("XWD positive and invalid-frame checks passed");
    }
}
