// SPDX-License-Identifier: GPL-3.0-only
package dev.ayaoriqa;
import android.app.Activity;
import android.os.Bundle;
import android.os.Process;
import android.system.Os;
import android.util.Log;
import android.util.Base64;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import android.media.*;
import java.security.MessageDigest;
import java.util.HashSet;
import java.util.concurrent.TimeUnit;
import java.util.zip.*;

public final class Proof extends Activity implements Runnable {
    private XDisplay display;
    private static final String TAG="AyaoriProof";
    private static void check(boolean ok,String msg) throws Exception {
        if(!ok) throw new IOException(msg);
    }
    // Mirror GameNative's matching Bionic prefix setup without overwriting
    // template files or packaging the PE trees twice in the APK.
    private static void populate(File root,String abi,String folder) throws Exception {
        File source=new File(root,"opt/wine/lib/wine/"+abi);
        File dest=new File(root,"home/xuser/.wine/drive_c/windows/"+folder);
        File[] files=source.listFiles();
        check(files!=null && dest.isDirectory(),"missing "+abi+" or "+folder);
        int copied=0;
        for(File src:files) {
            File dst=new File(dest,src.getName());
            if(!src.isFile() || dst.exists()) continue;
            Files.copy(src.toPath(),dst.toPath());
            copied++;
        }
        check(new File(dest,"kernel32.dll").isFile() &&
              new File(dest,"ntdll.dll").isFile(),"incomplete "+folder);
        Log.i(TAG,folder+" copied="+copied);
    }
    // A single outstanding pull, not a decoded file or an offline score.
    // The test driver issues each new event while the AudioTrack is playing.
    private void play(java.lang.Process child) throws Exception {
        DataInputStream in=new DataInputStream(new BufferedInputStream(child.getInputStream()));
        OutputStream commands=child.getOutputStream();
        byte[] marker="AYALIVE1".getBytes(StandardCharsets.US_ASCII);
        int matched=0;
        ByteArrayOutputStream preamble=new ByteArrayOutputStream();
        for(int i=0;i<65536 && matched<marker.length;i++) {
            int b=in.read();
            check(b>=0,"EOF before worker ready: "+preamble.toString("UTF-8"));
            if(i<512) preamble.write(b);
            matched=b==marker[matched]?matched+1:(b=='A'?1:0);
        }
        check(matched==marker.length,"missing worker signature");
        final int hz=48000, frames=4096, batches=48;
        int min=AudioTrack.getMinBufferSize(hz,AudioFormat.CHANNEL_OUT_STEREO,AudioFormat.ENCODING_PCM_16BIT);
        check(min>0,"invalid AudioTrack minimum");
        AudioTrack track=new AudioTrack.Builder()
            .setAudioAttributes(new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA)
                .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build())
            .setAudioFormat(new AudioFormat.Builder().setSampleRate(hz)
                .setChannelMask(AudioFormat.CHANNEL_OUT_STEREO).setEncoding(AudioFormat.ENCODING_PCM_16BIT).build())
            .setTransferMode(AudioTrack.MODE_STREAM).setBufferSizeInBytes(Math.max(min,frames*8)).build();
        try {
            check(track.getState()==AudioTrack.STATE_INITIALIZED,"AudioTrack init");
            AudioManager audio=(AudioManager)getSystemService(AUDIO_SERVICE);
            Log.i(TAG,"TRACK_READY stream rate="+track.getSampleRate()+" frames="+track.getBufferSizeInFrames()+
                " musicVol="+audio.getStreamVolume(AudioManager.STREAM_MUSIC));
            byte[] pcm=new byte[frames*4];
            MessageDigest hash=MessageDigest.getInstance("SHA-256");
            int lastHead=0;
            for(int i=0;i<batches;i++) {
                int command=(i==8?'C':i==28?'G':(i==20||i==40)?'-':'.');
                if(command!='.') {
                    int head=track.getPlaybackHeadPosition();
                    Log.i(TAG,"SEND "+(char)command+" seq="+i+" played="+head);
                    check(track.getPlayState()==AudioTrack.PLAYSTATE_PLAYING && head>lastHead,"playback stalled");
                    lastHead=head;
                }
                commands.write(command); commands.flush();
                check(in.read()==i && in.read()==command,"worker framing at "+i);
                in.readFully(pcm);
                hash.update(pcm);
                for(int pos=0;pos<pcm.length;) {
                    int n=track.write(pcm,pos,pcm.length-pos,AudioTrack.WRITE_BLOCKING);
                    check(n>0,"AudioTrack.write "+n);
                    pos+=n;
                }
                if(i==0) track.play();
            }
            commands.write('q'); commands.flush();
            long until=android.os.SystemClock.elapsedRealtime()+30000;
            while(track.getPlaybackHeadPosition()<frames*batches && android.os.SystemClock.elapsedRealtime()<until)
                Thread.sleep(25);
            int played=track.getPlaybackHeadPosition();
            AudioDeviceInfo route=track.getRoutedDevice();
            StringBuilder hex=new StringBuilder(64);
            for(byte b:hash.digest()) hex.append(Integer.toHexString((b&255)|256).substring(1));
            Log.i(TAG,"TRACK_END played="+played+" underruns="+track.getUnderrunCount()+
                " route="+(route==null?"none":route.getType())+" sha256="+hex);
            check(played>=frames*batches,"incomplete playback");
        } finally { track.release(); }
    }

    // External storage may not have mounted yet. Stream only the fixed
    // test's diagnostics, not the WAVs. Stay below logcat's line length,
    // preserving CRLF and non-text bytes from the Windows console.
    private static void trace(File log,String label) throws Exception {
        check(log.length()>0 && log.length()<=262144,"unexpected trace size");
        byte[] raw=Files.readAllBytes(log.toPath());
        for(int i=0;i<raw.length;i+=2048) {
            int n=Math.min(2048,raw.length-i);
            Log.i(TAG,label+" "+i+"/"+raw.length+" "+Base64.encodeToString(raw,i,n,Base64.NO_WRAP));
        }
    }
    public void run() {
        try {
            int uid=Process.myUid();
            File root=new File(getFilesDir(),"rootfs");
            Log.i(TAG,"package="+getPackageName()+" target="+getApplicationInfo().targetSdkVersion+
                " UID="+uid+" PID="+Process.myPid());
            check(uid>=10000 && uid<20000,"ordinary app UID required");
            check(root.mkdirs(),"clean private root required");
            byte[] buf=new byte[65536];
            HashSet<String> guestModes=new HashSet<>();
            try(BufferedReader list=new BufferedReader(new InputStreamReader(
                    getAssets().open("guest-modes.txt"),StandardCharsets.UTF_8))) {
                String line;
                while((line=list.readLine())!=null) guestModes.add(line);
            }
            try(ZipInputStream zip=new ZipInputStream(new BufferedInputStream(getAssets().open("payload.zip")))) {
                ZipEntry entry;
                while((entry=zip.getNextEntry())!=null) {
                    String name=entry.getName();
                    check(!name.startsWith("/") && !name.contains("../"),"bad payload path");
                    File file=new File(root,name);
                    file.getParentFile().mkdirs();
                    boolean wineInput=guestModes.remove(name);
                    try(OutputStream target=new FileOutputStream(file)) {
                        if(wineInput) Os.chmod(file.getPath(),0400);
                        int n;
                        while((n=zip.read(buf))!=-1) target.write(buf,0,n);
                    }
                    // Restore only the original guest S_IXUSR flag checked by
                    // Box64's FileExist(). These read-only x86-64 inputs are
                    // never commands to Android. Native code stays in the APK.
                    if(wineInput) Os.chmod(file.getPath(),0500);
                }
            }
            check(guestModes.isEmpty(),"missing guest input");
            File libs=new File(getApplicationInfo().nativeLibraryDir);
            File box=new File(libs,"libayaoribox.so");
            check(box.canExecute() && !box.canWrite(),"expected package-manager native executable");
            Log.i(TAG,"Box64 installed="+box+" readable="+box.canRead()+" writable="+box.canWrite());
            try(BufferedReader list=new BufferedReader(new FileReader(new File(root,"permissions.tsv")))) {
                String line;
                while((line=list.readLine())!=null) {
                    String[] cells=line.split("\t");
                    File dest=new File(root,cells[1]);
                    dest.getParentFile().mkdirs();
                    if(cells[0].equals("d")) {
                        check(dest.isDirectory() || dest.mkdirs(),"prefix directory");
                    }
                    else if(cells[0].equals("n")) {
                        File installed=new File(libs,cells[2]);
                        check(installed.isFile() && !installed.canWrite(),"native library not installed");
                        Os.symlink(installed.getPath(),dest.getPath());
                    }
                    else Os.symlink(cells[2],dest.getPath());
                }
            }
            populate(root,"x86_64-windows","system32");
            populate(root,"i386-windows","syswow64");
            File log=new File(getFilesDir(),"app.log");
            // The test harness itself comes from the signed APK, not a writable script.
            ByteArrayOutputStream cmd=new ByteArrayOutputStream();
            try(InputStream in=getAssets().open("command.txt")) {
                int n;
                while((n=in.read(buf))!=-1) cmd.write(buf,0,n);
            }
            String command=new String(cmd.toByteArray(),StandardCharsets.UTF_8);
            String owner=Integer.toString(uid),pid=Integer.toString(Process.myPid());
            Exception soundError=null;
            boolean dexed=getIntent().getBooleanExtra("dexed",false);
            if(dexed) {
                check(!getIntent().getBooleanExtra("guiOnly",false),"conflicting test modes");
                Log.i(TAG,"DEXED_DSP_ONLY no plugin window requested");
            }
            if(getIntent().getBooleanExtra("guiOnly",false)) {
                Log.i(TAG,"GUI_ONLY audio not tested");
            } else {
                java.lang.Process child=new ProcessBuilder("/system/bin/sh","-c",command,"proof",
                    owner,pid,box.getPath(),dexed?"dexed":"stream").directory(root).redirectError(log).start();
                try {
                    play(child);
                    check(child.waitFor(90,TimeUnit.SECONDS) && child.exitValue()==0,"audio worker exit");
                } catch(Exception failure) {
                    soundError=failure;
                    Log.e(TAG,"AUDIO_FAILED "+failure,failure);
                } finally {
                    if(child.isAlive()) child.destroyForcibly();
                    if(log.length()!=0) trace(log,"TRACE");
                }
            }
            if(dexed) {
                if(soundError!=null) throw soundError;
                Log.i(TAG,"TEST_OK");
                return;
            }
            // Independent GUI probe. Only actual attach + input + repaint
            // counts as success. Failure must not hide audio measurements.
            display.auth();
            File editorLog=new File(getFilesDir(),"editor.log");
            java.lang.Process editor=new ProcessBuilder("/system/bin/sh","-c",command,"proof",
                owner,pid,box.getPath(),"editor",libs.getPath()).directory(root).redirectErrorStream(true)
                .redirectOutput(editorLog).start();
            boolean exited=false;
            long deadline=android.os.SystemClock.elapsedRealtime()+2400000;
            while(android.os.SystemClock.elapsedRealtime()<deadline) {
                if(editor.waitFor(2,TimeUnit.SECONDS)) { exited=true;break; }
                try { display.update(editorLog); }
                catch(Exception e) { Log.e(TAG,"XWD error",e); break; }
            }
            if(!exited) editor.destroyForcibly();
            Log.i(TAG,"EDITOR_EXIT="+(exited?Integer.toString(editor.exitValue()):"timeout"));
            if(editorLog.length()!=0) trace(editorLog,"GUI");
            check(exited && editor.exitValue()==0,"editor did not succeed");
            check(display.shown && display.updated,"editor snapshots incomplete");
            if(soundError!=null) throw soundError;
            Log.i(TAG,"TEST_OK");
        } catch(Throwable e) { Log.e(TAG,"TEST_FAILED "+e,e); }
    }
    @Override public void onCreate(Bundle b) {
        super.onCreate(b);
        display=new XDisplay(this);
        if(b==null)new Thread(this).start();
    }
}
