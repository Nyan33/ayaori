// SPDX-License-Identifier: GPL-3.0-only
package dev.ayaoriqa;
import java.io.*;
import java.nio.file.Files;
import static dev.ayaoriqa.KeyTest.check;
public final class LocalChecksTest {
    static void verify(int uid,String line,boolean expect) throws Exception {
        try(BufferedReader in=new BufferedReader(new StringReader(line))) {
            LocalChecks.credentials(in,uid);
            check(expect,"credentials accepted");
        } catch(IOException fail) { check(!expect,"credentials refused"); }
    }
    public static void main(String[] args) throws Exception {
        String ok="Name:\tkeys\nUid:\t10126\t10126\t10126\t10126\nCapEff:\t0000000000000000\n";
        verify(10126,ok,true);verify(10000,ok,false);verify(0,ok.replace("10126","0"),false);
        verify(110126,ok.replace("10126","110126"),true);
        for(String s:new String[]{"",ok+ok,ok.substring(0,30),ok.replace("CapEff:","CapPrm:"),
               ok.replace("0000","0001"),ok.replace("0000",""),ok.replaceFirst("10126","10127")})
            verify(10126,s,false);
        File dir=Files.createTempDirectory("keys-storage").toFile();
        Files.createSymbolicLink(new File(dir,"outside").toPath(),dir.getParentFile().toPath());
        for(String path:new String[]{"/absolute","foo/../../bar","../root","inside\\bad","outside/data",""}) {
            try {LocalChecks.local(dir,path);throw new AssertionError("bad path accepted");}
            catch(IOException expected) { /* refused */ }
        }
        check(LocalChecks.local(dir,"work/keys.exe").getParentFile().getName().equals("work"),"valid");
        System.out.println("KEYS_STORAGE_OK four UID fields, CapEff, secondary profile, malformed status, escape and symlink refusal");
    }
}
