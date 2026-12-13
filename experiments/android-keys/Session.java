// SPDX-License-Identifier: GPL-3.0-only
package dev.ayaoriqa;

import android.content.Context;
import android.media.*;
import android.os.SystemClock;
import android.util.Log;
import java.io.*;
import java.util.concurrent.TimeUnit;
import static dev.ayaoriqa.Fixture.TAG;
import static dev.ayaoriqa.LocalChecks.require;

// One Activity foreground session. Only this producer touches the track;
// pressing Stop never waits for Wine, the DAC or a plug-in on the UI thread.
final class Session implements Runnable,KeyStream.Sink {
    interface View {
        void status(String text);
        void ready();
        void finished(String text);
        void level(float value);
    }
    private final Context context;
    private final View view;
    final KeyQueue queue=new KeyQueue();
    private volatile boolean stopping,started;
    private volatile WorkerGuard active;
    private AudioTrack track;
    private boolean playing;
    private String ending="Stopped";
    Session(Context app,View ui) {context=app.getApplicationContext();view=ui;}
    boolean stopping() { return stopping; }
    synchronized void stop(String reason) {
        if(stopping)return;
        ending=reason;
        stopping=true;
        queue.reset();
        WorkerGuard guard=active;
        if(guard!=null && !started)new Thread(guard::close,"Keys-cancel").start();
    }
    @Override public void log(String line) {Log.i(TAG,line);}
    @Override public void ready() {if(!stopping)view.ready();}
    @Override public void level(float peak) {view.level(peak);}
    @Override public long played() {return Integer.toUnsignedLong(track.getPlaybackHeadPosition());}
    @Override public int underruns() {return track.getUnderrunCount();}
    @Override public String route() {
        AudioDeviceInfo device=track.getRoutedDevice();
        return device==null?"none":Integer.toString(device.getType());
    }
    @Override public void write(float[] data) throws Exception {
        int offset=0;
        long end=SystemClock.elapsedRealtime()+1000;
        while(offset<data.length && !stopping) {
            int written=track.write(data,offset,data.length-offset,AudioTrack.WRITE_NON_BLOCKING);
            require(written>=0,"AudioTrack write: "+written);
            if(written>0)offset+=written;
            else {
                require(SystemClock.elapsedRealtime()<end,"Android audio queue stalled");
                Thread.sleep(1);
            }
        }
        if(!playing && !stopping) { track.play();playing=true; }
    }
    private void audio(KeyPipe wire,WorkerGuard guard) throws Exception {
        int format=AudioFormat.ENCODING_PCM_FLOAT, stereo=AudioFormat.CHANNEL_OUT_STEREO;
        int min=AudioTrack.getMinBufferSize(KeyPipe.RATE,stereo,format);
        require(min>0,"unsupported 48 kHz float stereo");
        AudioAttributes attributes=new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA)
            .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build();
        AudioManager manager=(AudioManager)context.getSystemService(Context.AUDIO_SERVICE);
        AudioFocusRequest focus=new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN_TRANSIENT)
            .setAudioAttributes(attributes).setWillPauseWhenDucked(true)
            .setOnAudioFocusChangeListener(change->{if(change<0)stop("Audio focus lost");}).build();
        require(manager.requestAudioFocus(focus)==AudioManager.AUDIOFOCUS_REQUEST_GRANTED,"audio focus unavailable");
        try {
            track=new AudioTrack.Builder().setAudioAttributes(attributes)
                .setAudioFormat(new AudioFormat.Builder().setSampleRate(KeyPipe.RATE)
                    .setChannelMask(stereo).setEncoding(format).build())
                .setPerformanceMode(AudioTrack.PERFORMANCE_MODE_LOW_LATENCY)
                .setTransferMode(AudioTrack.MODE_STREAM)
                .setBufferSizeInBytes(Math.max(min,6*KeyPipe.FRAMES*8)).build();
            require(track.getState()==AudioTrack.STATE_INITIALIZED,"AudioTrack init");
            log("KEYS_OUTPUT rate="+track.getSampleRate()+" block="+KeyPipe.FRAMES+
                " channels="+track.getChannelCount()+" buffer="+track.getBufferSizeInFrames()+
                " performance="+track.getPerformanceMode()+" volume="+manager.getStreamVolume(AudioManager.STREAM_MUSIC));
            KeyStream.pump(wire,queue,guard,this,this::stopping);
        } finally {
            if(track!=null) {
                try { if(playing) {track.pause();track.flush();} }
                finally {track.release();}
            }
            manager.abandonAudioFocusRequest(focus);
        }
    }
    private void trace(File logFile) {
        // Do not export logs, file contents or private paths. Only relay
        // lab markers and a bounded, local diagnostic on startup failure.
        try(BufferedReader lines=new BufferedReader(new FileReader(logFile))) {
            int shown=0;
            for(String line;(line=lines.readLine())!=null && shown<40;) {
                if(line.startsWith("KEYS_") || line.contains(":err:") || line.contains("not found") ||
                   line.contains("Permission denied") || line.contains("No such file")) {
                    log("CHILD "+line.substring(0,Math.min(240,line.length())));shown++;
                }
            }
        } catch(IOException error) {Log.w(TAG,"Could not read child log");}
    }
    @Override public void run() {
        String failure=null;
        try {
            Fixture fixture=new Fixture(context,this::stopping,view::status);
            ProcessBuilder builder=fixture.prepare();
            if(stopping)return;
            File logFile=new File(context.getFilesDir(),"live-keys.log");
            view.status("Starting Dexed   ·   Windows x64");
            java.lang.Process child=builder.redirectError(logFile).start();
            try(WorkerGuard guard=new WorkerGuard(child,120000,1500)) {
                active=guard;
                if(stopping)return;
                KeyPipe wire=new KeyPipe(guard.open("AYK1"),child.getOutputStream());
                started=true;
                trace(logFile);
                guard.arm("audio setup",12000);
                if(stopping)return;
                view.status("Opening Android audio");
                audio(wire,guard);
                require(child.waitFor(15,TimeUnit.SECONDS) && child.exitValue()==0,"worker did not exit cleanly");
                guard.check();
                log("KEYS_CLOSED status=0");
            } finally {
                active=null;
                trace(logFile);
            }
        } catch(Exception error) {
            if(!stopping || started) {
                failure=error.getMessage();
                if(failure==null || failure.length()>125)failure="Live audio session failed";
                Log.e(TAG,"KEYS_FAILED "+error,error);
            }
        } finally {
            view.finished(failure==null?ending:failure);
        }
    }
}
