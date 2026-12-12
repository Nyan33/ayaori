// SPDX-License-Identifier: GPL-3.0-only
package dev.ayaoriqa;

import java.awt.image.BufferedImage;
import java.io.ByteArrayOutputStream;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import javax.imageio.ImageIO;

// Host-side routing tests only. Never count them as a guest edit.
public final class AvdInputTest {
    private static final String APP="mCurrentFocus=Window{1cd0 u0 dev.ayaoriqa/dev.ayaoriqa.Proof}";
    private static final String ANR="mCurrentFocus=Window{aabb u0 Application Not Responding: com.android.systemui}";
    private static final class Mock implements AvdInput.Device {
        final ArrayDeque<String> windows=new ArrayDeque<>();
        final ArrayDeque<byte[]> frames=new ArrayDeque<>();
        final List<String> taps=new ArrayList<>();
        Path events;
        String initial="12-12 22:09:21.459 581 614 I am_proc_start: [0,3158,1001,com.android.phone]\n";
        String duringCapture="";
        Mock(String... focus) { windows.addAll(Arrays.asList(focus)); }
        public String focus() { return windows.remove(); }
        public byte[] screenshot() throws Exception {
            Files.writeString(events,initial+duringCapture);
            return frames.remove();
        }
        public void tap(int x,int y) { taps.add(x+","+y); }
    }

    private static void run(Mock device,boolean before,boolean pass,String... taps) throws Exception {
        Path dir=Files.createTempDirectory("ayaori-tap-");
        try {
            try {
                device.events=dir.resolve("anr.log");
                Files.writeString(device.events,device.initial);
                AvdInput.drive(device,dir,ProcessHandle.current().pid(),before,134,493);
                if(!pass) throw new AssertionError("accepted unexpected foreground");
            } catch(IllegalStateException bad) {
                if(pass) throw bad;
            }
            if(!device.taps.equals(Arrays.asList(taps))) throw new AssertionError(device.taps);
            if(Files.exists(dir.resolve("vst3-android-"+(before?"before":"after")+".png"))!=pass)
                throw new AssertionError("wrong screenshot acceptance");
        } finally {
            try(var paths=Files.list(dir)) {
                for(Path path:paths.toList()) Files.delete(path);
            }
            Files.delete(dir);
        }
    }
    private static byte[] encode(BufferedImage image) throws Exception {
        ByteArrayOutputStream bytes=new ByteArrayOutputStream();
        ImageIO.write(image,"png",bytes);
        return bytes.toByteArray();
    }
    public static void main(String[] args) throws Exception {
        BufferedImage view=new BufferedImage(480,800,BufferedImage.TYPE_INT_RGB);
        byte[] blank=encode(view);
        for(int i=120;i<150;i++) view.setRGB(i,493,i<<16);
        byte[] frame=encode(view);
        Mock shown=new Mock(APP,APP);
        shown.frames.add(frame);
        run(shown,true,true,"134,493");
        shown=new Mock(APP,APP);
        shown.frames.add(frame);
        run(shown,false,true);
        Mock lost=new Mock(APP,ANR);
        lost.frames.add(frame);
        run(lost,true,false);
        for(String event:new String[]{"12-12 22:09:16.008 581 3150 E ActivityManager: ANR in com.android.phone\n",
                "12-12 22:09:16.008 581 3150 I am_anr  : [0,123,com.android.systemui,0,timeout]\n"}) {
            Mock dirty=new Mock(APP,APP);
            dirty.initial+=event;
            run(dirty,true,false);
            Mock changed=new Mock(APP,APP);
            changed.duringCapture=event;
            changed.frames.add(frame);
            run(changed,true,false);
        }
        Mock empty=new Mock(APP);
        empty.initial="--------- beginning of events\n";
        run(empty,true,false);
        Mock flat=new Mock(APP);
        flat.frames.add(blank);
        run(flat,true,false);
        for(String bad:new String[]{"mCurrentFocus=null",APP+"\n"+APP,
                ANR.replace("com.android.systemui","dev.ayaoriqa"),APP.replace("u0","u1"),
                APP.replace(".Proof}",".ProofOther}")}) run(new Mock(bad),true,false);
        Mock different=new Mock(ANR);
        different.frames.add(frame);
        run(different,true,false);
        if(args.length==1) {
            byte[] real=Files.readAllBytes(Path.of(args[0]));
            Mock blocked=new Mock(ANR,APP,APP);
            blocked.frames.add(real);
            run(blocked,true,false);
            Mock covered=new Mock(APP);
            covered.frames.add(real);
            run(covered,true,false);
            Mock blockedAfter=new Mock(ANR);
            blockedAfter.frames.add(real);
            run(blockedAfter,false,false);
            System.out.println("AVD_ARCHIVED_OBSTRUCTION_OK no system dialog interaction");
        }
        System.out.println("AVD_INPUT_GUARD_OK foreground, single tap, overlay rejection");
    }
}
