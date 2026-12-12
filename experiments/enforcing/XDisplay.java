// SPDX-License-Identifier: GPL-3.0-only
package dev.ayaoriqa;

import android.app.Activity;
import android.graphics.Bitmap;
import android.util.Log;
import android.view.MotionEvent;
import android.view.WindowManager;
import android.view.Gravity;
import android.view.View;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.TextView;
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
    final TextView message;
    final String instrument;
    final String lib;
    volatile boolean acceptsTap;
    boolean shown,updated,desktopSeen;
    int[] initial;
    XDisplay(Activity a, LaunchProfile profile) {
        surface=profile.dexedWindow()?Xwd.DEXED:Xwd.SYNTH;
        instrument=profile.instrument();
        W=surface.W;
        H=surface.H;
        owner=a;
        lib=a.getApplicationInfo().nativeLibraryDir;
        usr=new File(a.getFilesDir(),"rootfs/usr");
        a.getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        view=new ImageView(a);
        view.setScaleType(ImageView.ScaleType.FIT_CENTER);
        view.setContentDescription(instrument+" · Windows VST3");
        FrameLayout root=new FrameLayout(a);
        root.setBackgroundColor(0xff17191d);
        root.addView(view);
        message=new TextView(a);
        message.setTextColor(0xffe6e5e2);
        message.setTextSize(16);
        message.setGravity(Gravity.CENTER);
        message.setMaxLines(5);
        int pad=(int)(24*a.getResources().getDisplayMetrics().density);
        message.setPadding(pad,pad,pad,pad);
        root.addView(message);
        a.setContentView(root);
        Xwd.Contact contact=surface.new Contact();
        int slop=android.view.ViewConfiguration.get(a).getScaledTouchSlop();
        view.setOnTouchListener((v,e)->{
            int action=e.getActionMasked();
            if(!acceptsTap || e.getPointerCount()!=1 || action==MotionEvent.ACTION_CANCEL ||
               action==MotionEvent.ACTION_POINTER_DOWN || action==MotionEvent.ACTION_POINTER_UP) {
                contact.cancel();
                return false;
            }
            int id=e.getPointerId(0),width=v.getWidth(),height=v.getHeight();
            if(action==MotionEvent.ACTION_DOWN)
                return contact.begin(id,e.getX(),e.getY(),width,height,slop);
            if(action!=MotionEvent.ACTION_MOVE && action!=MotionEvent.ACTION_UP) {
                contact.cancel();
                return false;
            }
            for(int i=0;i<e.getHistorySize();i++)
                if(!contact.move(id,e.getHistoricalX(i),e.getHistoricalY(i),width,height)) return false;
            if(action==MotionEvent.ACTION_MOVE)
                return contact.move(id,e.getX(),e.getY(),width,height);
            final int[] point=contact.release(id,e.getX(),e.getY(),width,height);
            if(point==null) return false;
            acceptsTap=false;
            Log.i(TAG,"TAP_CONTACT screenX="+Math.round(e.getRawX())+" screenY="+Math.round(e.getRawY())+
                    " x="+point[0]+" y="+point[1]);
            new Thread(()->click(point[0],point[1]),"Ayaori-touch").start();
            return true;
        });
    }
    void status(String text) {
        owner.runOnUiThread(()->{
            if(owner.isDestroyed() || view.getDrawable()!=null) return;
            message.setText(instrument+"\n"+text);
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
        "STATE_CAPTURED processor_bytes=", "STATE_RECALLED id=", "RECALL_CONFIGURED ",
        "RECALL_END batches=", "VST_MODULE_RELEASED", "VST_HOST_CLOSED", "EDITOR_FAILED:"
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
                if(STAGES[i].equals("X11_OK uid=")) status("Starting the Windows worker");
                if(STAGES[i].equals("WINE_CLIENT_JOINED")) status("Connecting to the Wine desktop");
                if(STAGES[i].equals("VST_STAGE load")) status("Loading the plug-in");
                if(STAGES[i].equals("VST_VIEW_ATTACHED")) status("Waiting for the first paint");
                if(STAGES[i].equals("EDITOR_READY name=") && integrated) status("Starting playback");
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
            // The live frame has no synthetic status or touch overlay.
            message.setVisibility(View.GONE);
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
