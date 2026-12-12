// SPDX-License-Identifier: GPL-3.0-only
package dev.ayaoriqa;
import java.io.IOException;
import java.util.Arrays;

public final class MonitorTrimTest {
    private static void reject(byte[] data) throws Exception {
        try { new MonitorTrim().apply(data); }
        catch(IOException expected) { return; }
        throw new AssertionError("invalid or clipping block accepted");
    }

    public static void main(String[] args) throws Exception {
        MonitorTrim trim=new MonitorTrim();
        byte[] pcm={(byte)0xff,(byte)0xff,1,0,0x21,0x11,(byte)0xdf,(byte)0xee};
        trim.apply(pcm);
        byte[] expected={(byte)0xfc,(byte)0xff,4,0,(byte)0x84,0x44,0x7c,(byte)0xbb};
        if(!Arrays.equals(pcm,expected) || trim.peak()!=17540) throw new AssertionError("trim or endian");
        byte[] quiet=new byte[16384];
        trim.apply(quiet);
        if(!Arrays.equals(quiet,new byte[16384]) || trim.peak()!=17540) throw new AssertionError("silence");
        reject(new byte[]{0,0,0,32});
        reject(new byte[]{0,(byte)0xe0,0,0});
        reject(new byte[]{0,0});
        MonitorTrim chord=new MonitorTrim(true);
        byte[] loud={(byte)0xa0,0x21,0x60,(byte)0xde};
        reject(loud.clone());
        chord.apply(loud);
        if(!Arrays.equals(loud,new byte[]{(byte)0xe0,0x64,0x20,(byte)0x9b}) || chord.peak()!=25824)
            throw new AssertionError("polyphonic trim or endian");
        System.out.println("MONITOR_TRIM_OK peak 4385 to 17540; exact silence; clipping rejected");
    }
}
