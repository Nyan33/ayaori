// SPDX-License-Identifier: GPL-3.0-only
package dev.ayaoriqa;

import android.app.Activity;
import android.graphics.Bitmap;
import android.util.Log;
import android.view.MotionEvent;
import android.view.WindowManager;
import android.widget.ImageView;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.security.SecureRandom;
import java.util.concurrent.TimeUnit;
import java.util.regex.*;

// A diagnostic Xvfb viewport, only for this process's authenticated X server.
// Reads pixels from the live display, not the plug-in's screenshot BMPs.
final class XDisplay {
    final Xwd surface;
    final int W,H;
    static final String TAG="AyaoriProof";
    final Activity owner;
    final File usr;
    final ImageView view;
    final String lib;
    volatile boolean acceptsTap;
    boolean shown,updated,desktopSeen;
    int[] initial;
    XDisplay(Activity a) {
        surface=a.getIntent().getBooleanExtra("dexedWindow",false)?Xwd.DEXED:Xwd.SYNTH;
        W=surface.W;
        H=surface.H;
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
                if(v.getWidth()<=0 || v.getHeight()<=0 || e.getPointerCount()!=1) return false;
                Xwd.Viewport bounds=surface.new Viewport(v.getWidth(),v.getHeight());
                final int x=bounds.desktopX(e.getX()),y=bounds.desktopY(e.getY());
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
    // Keep an early milestone trace even if a renderer hangs in attach
    // or shutdown. Only known literal labels leave the app here. This is
    // diagnostic: full worker logs and pixels remain mandatory for proof.
    private static final String[] STAGES={
        "X11_OK uid=", "VULKAN_XLIB_OK", "VULKAN_PROBE_FAILED",
        "WIN32_AWAIT_DESKTOP", "WINE_CLIENT_JOINED", "WINE_DESKTOP_READY",
        "WINE_DESKTOP_EXIT", "WINE_DESKTOP_INVALID", "WINE_DESKTOP_JOIN_TIMEOUT",
        "WIN32_OPEN_DESKTOP", "WIN32_DESKTOP hwnd=", "WIN32_WINDOW_OK",
        "WIN32_FAILED", "VST_STAGE load", "UI processor:", "VST_STAGE createView",
        "VST_STAGE attach", "VST_VIEW_ATTACHED", "EDITOR_READY name=",
        "DUPLEX_ARMED", "beginEdit id=", "endEdit id=", "EDITOR_OK parameter=",
        "VST_VIEW_REMOVED cycle=1", "REOPEN_OK normalized=", "VST_VIEW_REMOVED cycle=2",
        "EDITOR_FAILED:"
    };
    private final boolean[] reported=new boolean[STAGES.length];
    private long observedLength;
    private String current="";

    void update(File log,boolean integrated,boolean audioMoving) throws Exception {
        long length=log.length();
        if(length==0) return;
        if(length>262144) throw new IOException("worker trace overflow: "+length);
        if(length!=observedLength) {
            current=new String(Files.readAllBytes(log.toPath()),StandardCharsets.UTF_8);
            observedLength=length;
            for(int i=0;i<STAGES.length;i++) if(!reported[i] && current.contains(STAGES[i])) {
                Log.i(TAG,"EDITOR_PROGRESS "+STAGES[i]);
                reported[i]=true;
            }
        }
        if(updated) return;
        String s=current;
        if (!desktopSeen && !s.contains("VST_STAGE load")) {
            Matcher probe=Pattern.compile("WIN32_WINDOW_OK x=(\\d+) y=(\\d+) left=158249 right=a631c3").matcher(s);
            if(probe.find()) {
                int px=Integer.parseInt(probe.group(1)),py=Integer.parseInt(probe.group(2));
                int[] rgb=surface.decode(Files.readAllBytes(new File(usr,"tmp/Xvfb_screen0").toPath()));
                if(px>=0 && px<W-72 && py>=0 && py<H-24 &&
                   rgb[(py+24)*W+px+24]==0xff158249 && rgb[(py+24)*W+px+72]==0xffa631c3) {
                    desktopSeen=true;
                    Log.i(TAG,"WIN32_X11_CONFIRMED x="+px+" y="+py);
                }
            }
        }
        Matcher m=Pattern.compile("EDITOR_READY [^\\n]+clientX=(\\d+) clientY=(\\d+) desktopX=(\\d+) desktopY=(\\d+)").matcher(s);
        if(!m.find() || (integrated && (!audioMoving || !s.contains("DUPLEX_ARMED ")))) return;
        final boolean after=s.contains("EDITOR_OK parameter=");
        if(shown && !after) return;
        final int x=Integer.parseInt(m.group(3)),y=Integer.parseInt(m.group(4));
        int left=x-Integer.parseInt(m.group(1)),top=y-Integer.parseInt(m.group(2));
        int[] rgb=surface.decode(Files.readAllBytes(new File(usr,"tmp/Xvfb_screen0").toPath()));
        // The BMP is read for verification only. Display always uses the
        // live framebuffer, never this host snapshot or a CI screenshot.
        String side=after?"after":"before";
        File bmp=new File(owner.getFilesDir(),"rootfs/work/editor-"+side+".bmp");
        if(bmp.length()<54 || bmp.length()>54+W*H*4)
            throw new IOException("invalid window capture size "+bmp.length());
        int matched=surface.compare(rgb,Files.readAllBytes(bmp.toPath()),left,top);
        if(!after) initial=rgb;
        if(after && initial==null) throw new IOException("missing first paint");
        int repaint=after?surface.delta(initial,rgb,x,y):0;
        if(after && repaint<6) throw new IOException("no X11 checkbox repaint");
        Log.i(TAG,"SURFACE_OK side="+side+" matched="+matched+" changed="+repaint);
        final Bitmap frame=Bitmap.createBitmap(rgb,W,H,Bitmap.Config.ARGB_8888);
        shown=true;
        updated=after;
        owner.runOnUiThread(()->{
            view.setImageBitmap(frame);
            view.postDelayed(()->{
                int[] location=new int[2];
                view.getLocationOnScreen(location);
                if(view.getWidth()<=0 || view.getHeight()<=0 || owner.isDestroyed()) return;
                Xwd.Viewport bounds=surface.new Viewport(view.getWidth(),view.getHeight());
                int sx=location[0]+bounds.viewX(x),sy=location[1]+bounds.viewY(y);
                acceptsTap=!after;
                Log.i(TAG,(after?"FRAME_AFTER":"FRAME_BEFORE")+" x="+sx+" y="+sy);
            },500);
        });
    }
}
