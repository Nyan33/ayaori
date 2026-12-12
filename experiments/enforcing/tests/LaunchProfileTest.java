// SPDX-License-Identifier: GPL-3.0-only
package dev.ayaoriqa;

import java.io.ByteArrayInputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;

public final class LaunchProfileTest {
    static LaunchProfile parse(String raw) throws IOException {
        return LaunchProfile.read(new ByteArrayInputStream(raw.getBytes(StandardCharsets.US_ASCII)));
    }
    public static void main(String[] args) throws Exception {
        String[] workers={"editor","editor","integrated","dexed","dexed","dexed-window","dexed-live"};
        int i=0;
        for(LaunchProfile p:LaunchProfile.values()) {
            if(parse(p.name())!=p || !p.workerMode().equals(workers[i++])) throw new AssertionError(p);
            if(p.guiOnly()!=p.name().endsWith("_WINDOW") || p.integrated()!=p.name().endsWith("_LIVE"))
                throw new AssertionError("mode: "+p);
            if(p.dexedDSP() && p.dexedWindow()) throw new AssertionError("conflicting targets");
            if(p.instrument().equals("Dexed")!=p.name().startsWith("DEXED_")) throw new AssertionError(p);
        }
        for(String invalid:new String[]{"","dexed","DEXED_DSP\n","DEXED_DSP/OTHER",
                "DEXED_LIVE\u0000","DEXED_RECOVERY123456789012345678901234567890"}) {
            try { parse(invalid); throw new AssertionError("invalid mode accepted"); }
            catch(IOException expected) { /* Required rejection */ }
        }
        System.out.println("LAUNCH_PROFILES_OK seven signed modes, invalid data rejected");
    }
}
