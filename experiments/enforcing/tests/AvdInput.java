// SPDX-License-Identifier: GPL-3.0-only
package dev.ayaoriqa;

import java.awt.image.BufferedImage;
import java.io.ByteArrayInputStream;
import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashSet;
import java.util.HexFormat;
import java.util.concurrent.TimeUnit;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import javax.imageio.ImageIO;

// Host-side AVD driver, never part of Ayaori's APK. Only operate in this
// disposable emulator. Do not retry a tap: that could undo the first edit.
public final class AvdInput {
    private static final String SERIAL="emulator-5576";
    private static final Pattern WINDOW=Pattern.compile("mCurrentFocus=Window\\{[a-f0-9]+ u0 (.+)\\}");
    private static final String ANR="Application Not Responding: com.android.systemui";

    interface Device {
        String focus() throws Exception;
        byte[] screenshot() throws Exception;
        void tap(int x,int y) throws Exception;
    }

    private static void require(boolean condition,String reason) {
        if(!condition) throw new IllegalStateException(reason);
    }
    private static String title(String focus) {
        Matcher m=WINDOW.matcher(focus.strip());
        require(m.matches(),"ambiguous or missing foreground window");
        return m.group(1);
    }
    static boolean systemDialog(BufferedImage image) throws Exception {
        // Exact RGB of title and buttons, from live-evidence #49024386986
        // ("System UI isn't responding", "Close app", "Wait"). Do not
        // guess at dialog locations if the AOSP image or layout changes.
        if(image==null || image.getWidth()!=480 || image.getHeight()!=800) return false;
        MessageDigest sha=MessageDigest.getInstance("SHA-256");
        for(int y=316;y<518;y++) for(int x=44;x<435;x++) {
            int c=image.getRGB(x,y);
            for(int bit=16;bit>=0;bit-=8) sha.update((byte)(c>>bit));
        }
        return HexFormat.of().formatHex(sha.digest()).equals(
                "0beb0adc242653ec697c6006305eca92687d68f9e2447826c51d1d3b89f15671");
    }

    static void drive(Device device,Path evidence,boolean before,int x,int y) throws Exception {
        require(x>=15 && y>=15 && x<465 && y<785,"invalid control");
        String focus=device.focus();
        if(ANR.equals(title(focus))) {
            // The previous run's control coordinate fell *inside Wait*.
            // Retain the obstruction separately. Never attest it as a
            // plug-in frame. No Close app, Back, settings or service changes.
            byte[] blocked=device.screenshot();
            BufferedImage obstacle=ImageIO.read(new ByteArrayInputStream(blocked));
            Path record=evidence.resolve(before?"blocked-before.png":"blocked-after.png");
            require(!Files.exists(record),"repeated obstruction");
            Files.write(record,blocked);
            require(before && systemDialog(obstacle),"unexpected or repeated ANR");
            require(focus.equals(device.focus()),"dialog changed before Wait");
            System.out.println("AVD_SYSTEM_UI_WAIT once x=208 y=493");
            device.tap(208,493); // visibly inside Wait, away from the editor target
            String dialog=focus;
            for(int check=0; check<4 && focus.equals(dialog); check++) {
                Thread.sleep(1500);
                focus=device.focus();
            }
        }
        require(title(focus).matches("dev\\.ayaoriqa/(?:dev\\.ayaoriqa)?\\.Proof"),
                "editor is not the focused AVD window");
        String phase=before?"before":"after";
        Path path=evidence.resolve("vst3-android-"+phase+".png");
        require(!Files.exists(path),"duplicate frame");
        byte[] frame=device.screenshot();
        BufferedImage image=ImageIO.read(new ByteArrayInputStream(frame));
        require(image!=null && image.getWidth()==480 && image.getHeight()==800,
                "unexpected AVD viewport");
        require(!systemDialog(image),"System UI obscures the editor");
        HashSet<Integer> colors=new HashSet<>();
        for(int j=y-15;j<=y+15;j++) for(int i=x-15;i<=x+15;i++) colors.add(image.getRGB(i,j));
        require(colors.size()>=4,"flat control");
        require(focus.equals(device.focus()),"foreground window changed during capture");
        Files.write(path,frame);
        System.out.println("AVD_VISIBLE "+phase+" x="+x+" y="+y+" colors="+colors.size());
        if(before) {
            device.tap(x,y);
            System.out.println("AVD_INPUT_SENT x="+x+" y="+y);
        }
    }

    private static final class Emulator implements Device {
        private final Path output;
        Emulator(Path output) { this.output=output; }
        private void run(String... args) throws Exception {
            ArrayList<String> cmd=new ArrayList<>(Arrays.asList("adb","-s",SERIAL));
            cmd.addAll(Arrays.asList(args));
            Process p=new ProcessBuilder(cmd).redirectOutput(output.toFile())
                    .redirectError(ProcessBuilder.Redirect.INHERIT).start();
            if(!p.waitFor(40,TimeUnit.SECONDS)) {
                p.destroyForcibly();
                throw new IOException("AVD input request timed out");
            }
            require(p.exitValue()==0,"AVD input request failed");
        }
        public String focus() throws Exception {
            run("shell","[ \"$(id -u)\" = 2000 ] && [ \"$(getenforce)\" = Enforcing ] && "
                    +"[ \"$(getprop ro.boot.qemu)\" = 1 ] && "
                    +"dumpsys window displays | grep 'mCurrentFocus='");
            String window=Files.readString(output).strip();
            System.out.println("AVD_FOCUS "+window);
            return window;
        }
        public byte[] screenshot() throws Exception {
            run("exec-out","screencap","-p");
            return Files.readAllBytes(output);
        }
        public void tap(int x,int y) throws Exception {
            run("shell","input","tap",Integer.toString(x),Integer.toString(y));
        }
    }

    public static void main(String[] args) throws Exception {
        require(args.length==2 && (args[1].equals("before")||args[1].equals("after"))
                && SERIAL.equals(System.getenv("ANDROID_SERIAL")),"not the disposable Proof AVD");
        Path evidence=Path.of(args[0]);
        boolean before=args[1].equals("before");
        Matcher m=Pattern.compile("AyaoriProof: FRAME_"+(before?"BEFORE":"AFTER")+" x=(\\d+) y=(\\d+)$",
                Pattern.MULTILINE).matcher(Files.readString(evidence.resolve("launch.log")));
        require(m.find(),"missing control");
        int x=Integer.parseInt(m.group(1)),y=Integer.parseInt(m.group(2));
        require(!m.find(),"ambiguous control");
        Path output=Files.createTempFile("ayaori-avd-",".tmp");
        try { drive(new Emulator(output),evidence,before,x,y); }
        finally { Files.deleteIfExists(output); }
    }
}
