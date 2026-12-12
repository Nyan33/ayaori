// SPDX-License-Identifier: GPL-3.0-only
package dev.ayaoriqa;

import java.awt.image.BufferedImage;
import java.io.File;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.HashSet;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import javax.imageio.ImageIO;

// Host-side check of Android's actual compositor output. Never packaged
// in the APK. The internal XWD comparison is a separate, mandatory gate.
public final class CaptureProof {
    private static void require(boolean ok,String message) {
        if(!ok) throw new IllegalStateException(message);
    }

    private static int[] point(String trace,String key) {
        Matcher m=Pattern.compile("AyaoriProof: FRAME_"+key+" x=(\\d+) y=(\\d+)").matcher(trace);
        require(m.find(),"no Android frame: "+key);
        int[] pair={Integer.parseInt(m.group(1)),Integer.parseInt(m.group(2))};
        require(!m.find(),"ambiguous Android frame: "+key);
        return pair;
    }

    static int check(BufferedImage before,BufferedImage after,int x,int y) {
        require(before!=null && after!=null,"missing screenshot");
        int w=before.getWidth(),h=before.getHeight();
        require(w==after.getWidth() && h==after.getHeight(),"screenshot dimensions changed");
        int radius=Math.max(8,Math.min(w,h)/32);
        require(x>=radius && y>=radius && x<w-radius && y<h-radius,"tap outside the viewport");
        int changed=0, area=0;
        HashSet<Integer> colors=new HashSet<>();
        for(int j=y-radius;j<=y+radius;j++) for(int i=x-radius;i<=x+radius;i++) {
            int a=before.getRGB(i,j),b=after.getRGB(i,j);
            colors.add(a&0xffffff);
            int diff=0;
            for(int shift=0;shift<=16;shift+=8)
                diff+=Math.abs(((a>>shift)&255)-((b>>shift)&255));
            if(diff>=24) changed++;
            area++;
        }
        // Reject blank, repeated or completely unrelated frames. Exclude
        // status/navigation bar updates and the Android clock by design.
        require(colors.size()>=4,"flat screenshot around the control");
        require(changed>=3 && changed*2<area,"no localized checkbox change: "+changed+"/"+area);
        return changed;
    }

    public static void main(String[] args) throws Exception {
        File dir=new File(args[0]);
        String log=new String(Files.readAllBytes(new File(dir,"launch.log").toPath()),StandardCharsets.UTF_8);
        int[] p=point(log,"BEFORE"),q=point(log,"AFTER");
        require(p[0]==q[0] && p[1]==q[1],"viewport moved across the gesture");
        BufferedImage a=ImageIO.read(new File(dir,"vst3-android-before.png"));
        BufferedImage b=ImageIO.read(new File(dir,"vst3-android-after.png"));
        require(a!=null && a.getWidth()==480 && a.getHeight()==800,"unexpected AVD viewport");
        int count=check(a,b,p[0],p[1]);
        System.out.println("ANDROID_COMPOSITOR_OK x="+p[0]+" y="+p[1]+" changedPixels="+count);
    }
}
