// SPDX-License-Identifier: GPL-3.0-only
package dev.ayaoriqa;

import java.awt.Graphics2D;
import java.awt.RenderingHints;
import java.awt.image.BufferedImage;
import java.io.File;
import javax.imageio.ImageIO;

public final class CaptureProofTest {
    private static void reject(BufferedImage a,BufferedImage b,int x,int y) {
        try {
            CaptureProof.check(a,b,x,y);
            throw new AssertionError("invalid compositor proof accepted");
        } catch(IllegalStateException expected) { /* Required rejection */ }
    }
    // Offline projection of real desktop captures. This only tests
    // the comparator at AVD scale, never counts as Android evidence.
    private static BufferedImage project(BufferedImage source,Xwd.Viewport viewport) {
        BufferedImage result=new BufferedImage(480,800,BufferedImage.TYPE_INT_RGB);
        Graphics2D g=result.createGraphics();
        try {
            g.setRenderingHint(RenderingHints.KEY_INTERPOLATION,RenderingHints.VALUE_INTERPOLATION_BILINEAR);
            g.translate(viewport.left,viewport.top);
            g.scale(viewport.scale,viewport.scale);
            g.drawImage(source,11,37,null);
        } finally { g.dispose(); }
        return result;
    }

    public static void main(String[] args) throws Exception {
        BufferedImage a=new BufferedImage(480,800,BufferedImage.TYPE_INT_RGB);
        BufferedImage b=new BufferedImage(480,800,BufferedImage.TYPE_INT_RGB);
        reject(a,b,100,100);
        for(int j=60;j<140;j++) for(int i=60;i<140;i++) {
            a.setRGB(i,j,i<<16 | j<<8);
            b.setRGB(i,j,a.getRGB(i,j));
        }
        b.setRGB(1,1,0xffffff);
        reject(a,b,100,100);
        for(int j=97;j<101;j++) for(int i=98;i<103;i++) b.setRGB(i,j,0xffffff);
        if(CaptureProof.check(a,b,100,100)!=20) throw new AssertionError("wrong pixel count");
        reject(a,b,1,1);
        reject(a,new BufferedImage(480,800,BufferedImage.TYPE_INT_RGB),100,100);
        reject(a,new BufferedImage(480,799,BufferedImage.TYPE_INT_RGB),100,100);
        if(args.length==1) {
            BufferedImage before=ImageIO.read(new File(args[0],"editor-before.bmp"));
            BufferedImage after=ImageIO.read(new File(args[0],"editor-after.bmp"));
            boolean dexed=before.getWidth()==866;
            Xwd screen=dexed?Xwd.DEXED:Xwd.SYNTH;
            Xwd.Viewport viewport=screen.new Viewport(480,800);
            int x=viewport.viewX(dexed?286:36),y=viewport.viewY(dexed?551:355);
            BufferedImage first=project(before,viewport),second=project(after,viewport);
            int changed=CaptureProof.check(first,second,x,y);
            System.out.println("Projected desktop test, x="+x+" y="+y+" changedPixels="+changed);
        }
        System.out.println("CaptureProof accepted localized paint and rejected unrelated frames");
    }
}
