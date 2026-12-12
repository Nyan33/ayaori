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
import java.util.concurrent.FutureTask;
import java.util.zip.*;

public final class Proof extends Activity implements Runnable {
    private XDisplay display;
    private LaunchProfile profile;
    private volatile boolean audioMoving,disposed;
    private volatile WorkerGuard active;
    private static final long AUDIO_START=1200000, EDITOR_START=2400000;
    private WorkerGuard watch(java.lang.Process child,long timeout) throws IOException {
        // Emulated Wine cleanup alone took 24 seconds on one AOSP TCG run.
        // Leave time after an idle timeout to observe the child's real exit.
        WorkerGuard guard=new WorkerGuard(child,timeout,90000);
        active=guard;
        if(disposed) {
            guard.close();
            throw new IOException("activity closed");
        }
        return guard;
    }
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
    private void play(java.lang.Process child,WorkerGuard guard,boolean integrated,boolean dexed) throws Exception {
        PullSequence sequence=new PullSequence(integrated);
        DataInputStream in=guard.open(sequence.header());
        OutputStream commands=child.getOutputStream();
        guard.arm("AudioTrack setup",120000);
        final int hz=48000, frames=4096;
        MonitorTrim trim=dexed?new MonitorTrim(integrated):null;
        int min=AudioTrack.getMinBufferSize(hz,AudioFormat.CHANNEL_OUT_STEREO,AudioFormat.ENCODING_PCM_16BIT);
        check(min>0,"invalid AudioTrack minimum");
        AudioTrack track=new AudioTrack.Builder()
            .setAudioAttributes(new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA)
                .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build())
            .setAudioFormat(new AudioFormat.Builder().setSampleRate(hz)
                .setChannelMask(AudioFormat.CHANNEL_OUT_STEREO).setEncoding(AudioFormat.ENCODING_PCM_16BIT).build())
            .setTransferMode(AudioTrack.MODE_STREAM).setBufferSizeInBytes(Math.max(min,frames*(dexed?16:8))).build();
        try {
            check(track.getState()==AudioTrack.STATE_INITIALIZED,"AudioTrack init");
            AudioManager audio=(AudioManager)getSystemService(AUDIO_SERVICE);
            Log.i(TAG,"TRACK_READY stream rate="+track.getSampleRate()+" frames="+track.getBufferSizeInFrames()+
                " musicVol="+audio.getStreamVolume(AudioManager.STREAM_MUSIC));
            byte[] pcm=new byte[frames*4];
            MessageDigest hash=MessageDigest.getInstance("SHA-256");
            MessageDigest output=dexed?MessageDigest.getInstance("SHA-256"):null;
            int lastHead=0,armHead=0;
            while(!sequence.done()) {
                int i=sequence.count();
                int command=sequence.command();
                guard.arm("audio packet",120000);
                if(command!='.') {
                    int head=track.getPlaybackHeadPosition();
                    Log.i(TAG,"SEND "+(char)command+" seq="+i+" played="+head);
                    check(track.getPlayState()==AudioTrack.PLAYSTATE_PLAYING && head>lastHead,"playback stalled");
                    lastHead=head;
                }
                commands.write(command); commands.flush();
                boolean changed=sequence.acknowledge(in);
                in.readFully(pcm);
                if(changed) {
                    int head=track.getPlaybackHeadPosition();
                    check(audioMoving && head>armHead && track.getPlayState()==AudioTrack.PLAYSTATE_PLAYING,
                          "edit outside playback");
                    Log.i(TAG,"TRACK_EDIT seq="+i+" played="+head+(dexed?" mono=1":" bypass=1"));
                }
                hash.update(pcm);
                if(trim!=null) {
                    trim.apply(pcm);
                    output.update(pcm);
                }
                for(int pos=0;pos<pcm.length;) {
                    int n=track.write(pcm,pos,pcm.length-pos,AudioTrack.WRITE_BLOCKING);
                    check(n>0,"AudioTrack.write "+n);
                    pos+=n;
                }
                if(i==0) track.play();
                if(integrated && i>=13 && !audioMoving) {
                    int head=track.getPlaybackHeadPosition();
                    if(head>8*frames && track.getPlayState()==AudioTrack.PLAYSTATE_PLAYING) {
                        armHead=head;
                        Log.i(TAG,"TRACK_ARMED seq="+i+" played="+head);
                        audioMoving=true;
                    }
                }
            }
            guard.arm("drain and stop",integrated?300000:120000);
            int batches=sequence.count();
            commands.write(integrated?'r':'q'); commands.flush();
            long until=android.os.SystemClock.elapsedRealtime()+30000;
            while(track.getPlaybackHeadPosition()<frames*batches && android.os.SystemClock.elapsedRealtime()<until)
                Thread.sleep(25);
            int played=track.getPlaybackHeadPosition();
            AudioDeviceInfo route=track.getRoutedDevice();
            if(trim!=null) {
                StringBuilder proof=new StringBuilder(64);
                for(byte b:output.digest()) proof.append(Integer.toHexString((b&255)|256).substring(1));
                Log.i(TAG,"TRACK_TRIM gain="+trim.gain+" peak="+trim.peak()+" sha256="+proof);
            }
            StringBuilder hex=new StringBuilder(64);
            for(byte b:hash.digest()) hex.append(Integer.toHexString((b&255)|256).substring(1));
            Log.i(TAG,"TRACK_END played="+played+" underruns="+track.getUnderrunCount()+
                " route="+(route==null?"none":route.getType())+" sha256="+hex);
            check(played>=frames*batches,"incomplete playback");
        } finally { track.release(); }
        if(integrated) {
            // No device replay here. Probe a new component, not a held
            // note or cached PCM, while the independent UI check finishes.
            // The TCG guest took 156 s to attach its first Dexed view.
            // Two more real attachments and the 60 s capture hold still
            // share the fixed outer VM deadline.
            guard.arm("post-restore PCM",600000);
            Log.i(TAG,RecallProbe.run(in,commands,dexed));
            guard.arm("post-restore shutdown",90000);
        }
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
            check(root.mkdirs(),"This one-shot test requires a clean virtual device.");
            display.status("Unpacking Windows files");
            long extracted=0, nextStatus=32L<<20;
            byte[] buf=new byte[65536];
            HashSet<String> guestModes=new HashSet<>();
            try(BufferedReader list=new BufferedReader(new InputStreamReader(
                    getAssets().open("guest-modes.txt"),StandardCharsets.UTF_8))) {
                String line;
                while((line=list.readLine())!=null) guestModes.add(line);
            }
            try(ZipInputStream zip=new ZipInputStream(new BufferedInputStream(getAssets().open("payload.zip"),buf.length))) {
                ZipEntry entry;
                while((entry=zip.getNextEntry())!=null) {
                    String name=entry.getName();
                    check(!name.startsWith("/") && !name.contains("../"),"bad payload path");
                    File file=new File(root,name);
                    file.getParentFile().mkdirs();
                    boolean wineInput=guestModes.remove(name);
                    try(OutputStream target=new FileOutputStream(file)) {
                        if(wineInput) Os.chmod(file.getPath(),0400);
                        extracted+=PayloadCopy.entry(zip,target,buf,()->disposed);
                    }
                    if(extracted>=nextStatus) {
                        display.status("Unpacking Windows files · "+(extracted>>20)+" MiB");
                        nextStatus=extracted+(32L<<20);
                    }
                    // Restore only the original guest S_IXUSR flag checked by
                    // Box64's FileExist(). These read-only x86-64 inputs are
                    // never commands to Android. Native code stays in the APK.
                    if(wineInput) Os.chmod(file.getPath(),0500);
                }
            }
            check(guestModes.isEmpty(),"missing guest input");
            Log.i(TAG,"PAYLOAD_BYTES "+extracted);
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
            display.status("Preparing the private Wine session");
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
            boolean dexed=profile.dexedDSP();
            final boolean dexedWindow=profile.dexedWindow();
            final boolean integrated=profile.integrated();
            if(dexed) Log.i(TAG,"DEXED_DSP_ONLY no plugin window requested");
            if(dexedWindow) Log.i(TAG,"DEXED_WINDOW real JUCE controller");
            if(profile==LaunchProfile.DEXED_RECOVERY) {
                display.status("Checking missing plug-in recovery");
                File missing=new File(getFilesDir(),"missing.log");
                try {
                    FaultCheck.missing(new ProcessBuilder("/system/bin/sh","-c",command,"proof",
                        owner,pid,box.getPath(),"missing").directory(root),missing,AUDIO_START,this::watch);
                } finally { if(missing.length()>0) trace(missing,"MISSING"); }
                Log.i(TAG,"MISSING_REJECTED");
                check(!disposed,"activity closed");
                display.status("Checking stalled worker recovery");
                File idle=new File(getFilesDir(),"idle.log");
                try {
                    FaultCheck.stalled(new ProcessBuilder("/system/bin/sh","-c",command,"proof",
                        owner,pid,box.getPath(),"dexed").directory(root),idle,AUDIO_START,5000,this::watch);
                } finally { if(idle.length()>0) trace(idle,"IDLE"); }
                Log.i(TAG,"BLOCKED_PIPE_STOPPED");
                check(!disposed,"activity closed");
            }
            if(integrated) {
                Log.i(TAG,"INTEGRATED same UI-enabled VST3 instance");
            } else if(profile.guiOnly()) {
                Log.i(TAG,"GUI_ONLY audio not tested");
            } else {
                display.status("Starting the audio worker");
                java.lang.Process child=new ProcessBuilder("/system/bin/sh","-c",command,"proof",
                    owner,pid,box.getPath(),dexed?"dexed":"stream").directory(root).redirectError(log).start();
                try(WorkerGuard guard=watch(child,AUDIO_START)) {
                    try {
                        play(child,guard,false,dexed);
                        check(child.waitFor(90,TimeUnit.SECONDS) && child.exitValue()==0,"audio worker exit");
                    } finally { guard.check(); }
                } catch(Exception failure) {
                    soundError=failure;
                    Log.e(TAG,"AUDIO_FAILED "+failure,failure);
                } finally {
                    if(log.length()!=0) trace(log,"TRACE");
                }
            }
            if(dexed) {
                if(soundError!=null) throw soundError;
                display.status("Playback finished · checking the device recording separately");
                Log.i(TAG,"TEST_OK");
                return;
            }
            // Independent GUI probe. Only actual attach + input + repaint
            // counts as success. Failure must not hide audio measurements.
            display.status("Starting the private display");
            display.auth();
            File editorLog=new File(getFilesDir(),"editor.log");
            ProcessBuilder builder=new ProcessBuilder("/system/bin/sh","-c",command,"proof",
                owner,pid,box.getPath(),profile.workerMode(),libs.getPath()).directory(root);
            if(integrated) builder.redirectError(editorLog);
            else builder.redirectErrorStream(true).redirectOutput(editorLog);
            java.lang.Process editor=builder.start();
            boolean exited=false;
            try(WorkerGuard guard=watch(editor,EDITOR_START)) {
                FutureTask<Void> player=new FutureTask<>(()->{ play(editor,guard,true,dexedWindow); return null; });
                try {
                    if(integrated) new Thread(player,"Ayaori-track").start();
                    long deadline=android.os.SystemClock.elapsedRealtime()+EDITOR_START;
                    while(android.os.SystemClock.elapsedRealtime()<deadline) {
                        if(editor.waitFor(2,TimeUnit.SECONDS)) { exited=true;break; }
                        if(integrated && player.isDone()) player.get();
                        try {
                            boolean first=!display.shown;
                            display.update(editorLog,integrated,audioMoving);
                            // Preserve the actual first paint even if the host
                            // aborts early due to an obstructed AVD. This is
                            // never a substitute for the complete GUI trace.
                            if(first && display.shown) trace(editorLog,"PREVIEW");
                        }
                        catch(Exception e) { Log.e(TAG,"XWD error",e); break; }
                    }
                    if(integrated && exited) player.get(45,TimeUnit.SECONDS);
                } finally {
                    if(integrated && !player.isDone()) player.cancel(true);
                    guard.check();
                }
            } finally {
                Log.i(TAG,"EDITOR_EXIT="+(exited?Integer.toString(editor.exitValue()):"timeout"));
                if(editorLog.length()!=0) trace(editorLog,"GUI");
            }
            check(exited && editor.exitValue()==0,"editor did not succeed");
            check(display.shown && display.updated,"editor snapshots incomplete");
            if(soundError!=null) throw soundError;
            Log.i(TAG,"TEST_OK");
        } catch(Throwable e) {
            Log.e(TAG,"TEST_FAILED "+e,e);
            display.status("Test stopped · "+(e.getMessage()==null?"see the lab log":e.getMessage()));
        }
    }
    @Override public void onDestroy() {
        disposed=true;
        WorkerGuard guard=active;
        if(guard!=null) new Thread(guard::close,"Ayaori-stop").start();
        super.onDestroy();
    }
    @Override public void onCreate(Bundle b) {
        super.onCreate(b);
        try(InputStream in=getAssets().open("launch-profile.txt")) {
            profile=LaunchProfile.read(in);
        } catch(IOException e) {
            // An empty CI shell is never a runnable, signed instrument.
            Log.e(TAG,"TEST_FAILED missing or invalid signed profile",e);
            finish();
            return;
        }
        Log.i(TAG,"LAUNCH_PROFILE "+profile.name());
        display=new XDisplay(this,profile);
        if(b==null) new Thread(this,"Ayaori-lab").start();
        else display.status("This one-shot test requires a fresh virtual device.");
    }
}
