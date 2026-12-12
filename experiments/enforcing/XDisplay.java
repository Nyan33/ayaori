// SPDX-License-Identifier: GPL-3.0-only
package dev.ayaoriqa;

import android.app.Activity;
import android.graphics.Bitmap;
import android.util.Log;
import android.view.MotionEvent;
import android.view.WindowManager;
import android.widget.ImageView;
import java.io.*;
import java.nio.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.security.SecureRandom;
import java.util.concurrent.TimeUnit;
import java.util.regex.*;

// A diagnostic Xvfb viewport, only for this process's authenticated X server.
// Reads pixels from the live display, not the plug-in's screenshot BMPs.
final class XDisplay {
    static final int W=640,H=480;
    static final String TAG="AyaoriProof";
    final Activity owner;
    final File usr;
    final ImageView view;
    final String lib;
    volatile boolean acceptsTap;
    boolean shown,updated,desktopSeen;
    XDisplay(Activity a) {
        owner=a;
        lib=a.getApplicationInfo().nativeLibraryDir;
        usr=new File(a.getFilesDir(),"rootfs/usr");
        a.getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        view=new ImageView(a);
        view.setScaleType(ImageView.ScaleType.FIT_CENTER);
        a.setContentView(view);
        view.setOnTouchListener((v,e)->{
            if (!acceptsTap) return false;
            if (e.getActionMasked()==MotionEvent.ACTION_UP) {
                float scale=Math.min(v.getWidth()/(float)W,v.getHeight()/(float)H);
                final int x=Math.round((e.getX()-(v.getWidth()-W*scale)/2)/scale);
                final int y=Math.round((e.getY()-(v.getHeight()-H*scale)/2)/scale);
                if(x>=0 && x<W && y>=0 && y<H) {
                    acceptsTap=false;
                    new Thread(()->click(x,y)).start();
                }
            }
            return true;
        });
    }
    void auth() throws Exception {
        byte[] cookie=new byte[16], scheme="MIT-MAGIC-COOKIE-1".getBytes(StandardCharsets.US_ASCII);
        new SecureRandom().nextBytes(cookie);
        try(DataOutputStream auth=new DataOutputStream(new FileOutputStream(new File(usr,".Xauthority")))) {
            auth.writeShort(65535); auth.writeShort(0);
            auth.writeShort(1); auth.writeByte('0');
            auth.writeShort(scheme.length); auth.write(scheme);
            auth.writeShort(cookie.length); auth.write(cookie);
        }
    }
    void click(int x,int y) {
        try {
            ProcessBuilder pb=new ProcessBuilder(lib+"/libayaorix11probe.so","click",
                Integer.toString(x),Integer.toString(y));
            pb.environment().put("LD_LIBRARY_PATH",lib+":"+usr+"/native-aliases");
            pb.environment().put("DISPLAY",":0");
            pb.environment().put("XAUTHORITY",usr+"/.Xauthority");
            java.lang.Process p=pb.redirectErrorStream(true).start();
            if(!p.waitFor(45,TimeUnit.SECONDS)) { p.destroyForcibly();throw new IOException("click timeout"); }
            if(p.exitValue()!=0) throw new IOException("click exit "+p.exitValue());
            Log.i(TAG,"TAP_SENT x="+x+" y="+y);
        } catch(Exception e) { Log.e(TAG,"TAP_FAILED",e); }
    }
    // XWD file header is big endian; Xvfb's 24-bit TrueColor pixels are
    // stored in 32-bit little-endian words on the ARM64 guest.
    static int[] decode(byte[] bytes) throws IOException {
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
    void update(File log) throws Exception {
        if(updated || !log.exists() || log.length()>262144) return;
        String s=new String(Files.readAllBytes(log.toPath()),StandardCharsets.UTF_8);
        if (!desktopSeen && !s.contains("VST_STAGE load")) {
            Matcher probe=Pattern.compile("WIN32_WINDOW_OK x=(\\d+) y=(\\d+) left=158249 right=a631c3").matcher(s);
            if(probe.find()) {
                int px=Integer.parseInt(probe.group(1)),py=Integer.parseInt(probe.group(2));
                int[] rgb=decode(Files.readAllBytes(new File(usr,"tmp/Xvfb_screen0").toPath()));
                if(px>=0 && px<W-72 && py>=0 && py<H-24 &&
                   rgb[(py+24)*W+px+24]==0xff158249 && rgb[(py+24)*W+px+72]==0xffa631c3) {
                    desktopSeen=true;
                    Log.i(TAG,"WIN32_X11_CONFIRMED x="+px+" y="+py);
                }
            }
        }
        Matcher m=Pattern.compile("EDITOR_READY [^\\n]+desktopX=(\\d+) desktopY=(\\d+)").matcher(s);
        if(!m.find()) return;
        final boolean after=s.contains("EDITOR_OK parameter=");
        if(shown && !after) return;
        final int x=Integer.parseInt(m.group(1)),y=Integer.parseInt(m.group(2));
        final Bitmap frame=Bitmap.createBitmap(decode(Files.readAllBytes(
            new File(usr,"tmp/Xvfb_screen0").toPath())),W,H,Bitmap.Config.ARGB_8888);
        shown=true;
        updated=after;
        owner.runOnUiThread(()->{
            view.setImageBitmap(frame);
            view.postDelayed(()->{
                int[] location=new int[2];
                view.getLocationOnScreen(location);
                float scale=Math.min(view.getWidth()/(float)W,view.getHeight()/(float)H);
                int sx=location[0]+Math.round((view.getWidth()-W*scale)/2+x*scale);
                int sy=location[1]+Math.round((view.getHeight()-H*scale)/2+y*scale);
                acceptsTap=!after;
                Log.i(TAG,(after?"FRAME_AFTER":"FRAME_BEFORE")+" x="+sx+" y="+sy);
            },500);
        });
    }
}
