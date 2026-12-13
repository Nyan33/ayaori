// SPDX-License-Identifier: GPL-3.0-only
package dev.ayaoriqa;

import android.app.Activity;
import android.os.Bundle;
import android.util.Log;
import android.graphics.*;
import android.view.*;
import android.widget.*;
import java.util.concurrent.atomic.AtomicBoolean;
import static dev.ayaoriqa.Fixture.TAG;

// Private instrument lab, not the Studio UI. All note edges originate in
// MotionEvent; there is no Intent, timer, score or test-tone trigger.
public final class LiveKeys extends Activity implements Session.View {
    private static final AtomicBoolean BUSY=new AtomicBoolean();
    private static final int SURFACE=0xff1b1e23, TEXT=0xffe3e6eb, SUB=0xffaeb6c2, AMBER=0xffffba61;
    private volatile Session current;
    private Piano piano;
    private TextView detail,range;
    private Button power,lower,higher,panic;
    private boolean playable,first=true,foreground;
    private int dp(int n) {return Math.round(n*getResources().getDisplayMetrics().density);}
    private TextView label(String text,float size,int color) {
        TextView v=new TextView(this);
        v.setText(text);v.setTextColor(color);v.setTextSize(size);v.setGravity(Gravity.CENTER_VERTICAL);
        v.setSingleLine(true);v.setEllipsize(android.text.TextUtils.TruncateAt.END);
        return v;
    }
    private Button button(String name,String desc,View.OnClickListener handler) {
        Button v=new Button(this,null,android.R.attr.borderlessButtonStyle);
        v.setText(name);v.setContentDescription(desc);v.setAllCaps(false);v.setTextSize(16);
        v.setMinWidth(0);v.setMinimumWidth(0);v.setPadding(0,0,0,0);v.setTextColor(AMBER);
        v.setOnClickListener(handler);
        return v;
    }
    private LinearLayout row() {
        LinearLayout view=new LinearLayout(this);view.setGravity(Gravity.CENTER_VERTICAL);
        return view;
    }
    private LinearLayout.LayoutParams grow() {
        return new LinearLayout.LayoutParams(0,-1,1f);
    }
    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        LinearLayout root=new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setBackgroundColor(SURFACE);
        root.setOnApplyWindowInsetsListener((v,insets)->{
            v.setPadding(insets.getSystemWindowInsetLeft()+dp(10),insets.getSystemWindowInsetTop()+dp(4),
                    insets.getSystemWindowInsetRight()+dp(10),insets.getSystemWindowInsetBottom()+dp(10));
            return insets;
        });
        LinearLayout top=row(),tools=row();
        TextView title=label("Dexed   /   Live Keys",19,TEXT);
        title.setTypeface(Typeface.create("sans-serif-medium",Typeface.NORMAL));
        top.addView(title,grow());
        power=button("Stop","Start or stop the Dexed worker",v->{
            if(current==null)start();else stop("Stopped");
        });
        top.addView(power,dp(70),dp(48));
        root.addView(top,-1,dp(48));
        detail=label("Preparing instrument",13,SUB);
        root.addView(detail,-1,dp(28));
        piano=new Piano();
        lower=button("−","Octave down",v->shift(-1));
        higher=button("+","Octave up",v->shift(1));
        panic=button("Quiet","Release all notes",v->piano.release("quiet"));
        range=label("",15,TEXT);
        range.setGravity(Gravity.CENTER);
        tools.addView(lower,dp(48),dp(48));tools.addView(range,dp(90),dp(48));
        tools.addView(higher,dp(48),dp(48));tools.addView(new View(this),grow());
        tools.addView(panic,dp(64),dp(48));
        root.addView(tools,-1,dp(48));
        root.addView(piano,new LinearLayout.LayoutParams(-1,0,1f));
        setContentView(root);
        controls(false);
    }
    private void controls(boolean ready) {
        playable=ready;
        lower.setEnabled(ready && piano.keys.base()>24);
        higher.setEnabled(ready && piano.keys.base()<96);
        panic.setEnabled(ready);
        range.setText(Keybed.name(piano.keys.base())+" – "+Keybed.name(piano.keys.base()+12));
        for(Button v:new Button[]{lower,higher,panic})v.setAlpha(v.isEnabled()?1:.33f);
        if(ready)getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        else getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        piano.invalidate();
    }
    private void shift(int delta) {
        piano.keys.octave(delta);
        controls(playable);
        piano.boundsLog();
    }
    private void start() {
        if(!foreground || current!=null)return;
        if(!BUSY.compareAndSet(false,true)) {
            power.setText("Start");power.setEnabled(true);
            detail.setText("Closing previous session. Tap Start in a moment.");
            return;
        }
        controls(false);
        power.setEnabled(true);power.setText("Stop");
        detail.setText("Checking local instrument");
        current=new Session(getApplicationContext(),this);
        new Thread(current,"Ayaori-Live-Keys").start();
    }
    private void stop(String reason) {
        if(current==null || current.stopping())return;
        piano.release(reason);controls(false);
        power.setEnabled(false);detail.setText("Stopping Dexed");
        current.stop(reason);
    }
    @Override protected void onResume() {
        super.onResume();
        foreground=true;
        if(first) {first=false;start();}
    }
    @Override protected void onPause() {
        foreground=false;stop("Paused   ·   Tap Start to play");super.onPause();
    }
    @Override public void onWindowFocusChanged(boolean focus) {
        super.onWindowFocusChanged(focus);
        if(!focus && playable && piano!=null)piano.release("focus");
    }
    @Override public void status(String line) {
        runOnUiThread(()->{if(current!=null && !current.stopping())detail.setText(line);});
    }
    @Override public void ready() {
        runOnUiThread(()->{
            if(!foreground || current==null || current.stopping())return;
            controls(true);
            detail.setText("Live   ·   VST3 x64   ·   48 kHz stereo");
            piano.boundsLog();
        });
    }
    @Override public void finished(String line) {
        BUSY.set(false);
        runOnUiThread(()->{
            current=null;
            if(isDestroyed())return;
            piano.release("end");controls(false);
            piano.amplitude=0;
            power.setEnabled(true);power.setText("Start");detail.setText(line);
        });
    }
    @Override public void level(float peak) {
        runOnUiThread(()->{
            if(playable) {
                piano.amplitude=Math.max(Math.min(peak*3,1),piano.amplitude*.60f);
                piano.invalidate();
            }
        });
    }
    private final class Piano extends View implements Keybed.Output {
        final Keybed keys=new Keybed(this);
        final Paint paint=new Paint(Paint.ANTI_ALIAS_FLAG);
        float amplitude;
        Piano() {super(LiveKeys.this);setContentDescription("Play the Dexed piano");}
        float top() {return dp(12);}
        void boundsLog() {
            int[] at=new int[2];getLocationOnScreen(at);
            Log.i(TAG,"KEYS_RECT left="+at[0]+" top="+(at[1]+(int)top())+" width="+getWidth()+
                " height="+(getHeight()-(int)top())+" base="+keys.base());
        }
        @Override public boolean note(int id,int key,int velocity) {
            Session session=current;
            if(!playable || session==null || session.stopping())return false;
            long time=System.nanoTime();
            boolean accepted=session.queue.push(id,key,velocity,time);
            Log.i(TAG,"KEYS_TOUCH pointer="+id+" key="+key+" velocity="+velocity+
                    " eventUs="+(time/1000)+" accepted="+accepted);
            return accepted;
        }
        @Override public void quiet(String why) {
            if(current!=null) {current.queue.reset();Log.i(TAG,"KEYS_RESET reason="+why);}
        }
        void release(String why) {keys.quiet(why);invalidate();}
        @Override protected void onSizeChanged(int w,int h,int oldW,int oldH) {
            super.onSizeChanged(w,h,oldW,oldH);
            if(playable && (w!=oldW || h!=oldH)) {release("resize");post(this::boundsLog);}
        }
        private void move(MotionEvent e,int i) {
            keys.move(e.getPointerId(i),8f*e.getX(i)/getWidth(),(e.getY(i)-top())/(getHeight()-top()));
        }
        @Override public boolean onTouchEvent(MotionEvent e) {
            if(!playable || !hasWindowFocus() || e.isFromSource(InputDevice.SOURCE_MOUSE) &&
                 (e.getButtonState() & MotionEvent.BUTTON_SECONDARY)!=0)return false;
            int action=e.getActionMasked(),index=e.getActionIndex();
            switch(action) {
                case MotionEvent.ACTION_DOWN:
                    getParent().requestDisallowInterceptTouchEvent(true);
                    move(e,index);break;
                case MotionEvent.ACTION_POINTER_DOWN:move(e,index);break;
                case MotionEvent.ACTION_MOVE:
                    for(int i=0;i<e.getPointerCount();i++)move(e,i);
                    break;
                case MotionEvent.ACTION_UP:
                case MotionEvent.ACTION_POINTER_UP:
                    keys.up(e.getPointerId(index));
                    if(action==MotionEvent.ACTION_UP)getParent().requestDisallowInterceptTouchEvent(false);
                    break;
                case MotionEvent.ACTION_CANCEL:release("cancel");break;
                default:return false;
            }
            invalidate();return true;
        }
        @Override protected void onDraw(Canvas c) {
            int w=getWidth(),h=getHeight();
            if(h<=top())return;
            float unit=w/8f,r=dp(4),top=top(),edge=dp(5);
            paint.setColor(0xff323840);c.drawRect(0,0,w,dp(3),paint);
            paint.setColor(0xff79dcc5);c.drawRect(0,0,w*amplitude,dp(3),paint);
            paint.setTextAlign(Paint.Align.CENTER);
            paint.setTextSize(Math.min(dp(14),unit*.33f));
            for(int i=0;i<8;i++) {
                int pitch=keys.base()+Keybed.WHITE[i];
                boolean down=keys.active(pitch);
                float x=i*unit+1,right=(i+1)*unit-1;
                paint.setColor(down?0xffa56c2a:0xff747b85);
                c.drawRoundRect(x,top,right,h,r,r,paint);
                paint.setColor(down?AMBER:(playable?0xffe1e5ea:0xff747a83));
                c.drawRoundRect(x,top,right,h-(down?1:edge),r,r,paint);
                paint.setColor(0xff383d46);
                c.drawText(Keybed.name(pitch),(i+.5f)*unit,h-dp(17),paint);
            }
            for(int i=0;i<7;i++)if(Keybed.BLACK[i]>=0) {
                boolean down=keys.active(keys.base()+Keybed.BLACK[i]);
                float x=(i+1-Keybed.HALF_BLACK)*unit,right=(i+1+Keybed.HALF_BLACK)*unit;
                float bottom=top+(h-top)*Keybed.BLACK_HEIGHT;
                paint.setColor(0x68000000);
                c.drawRoundRect(x-1,top,right+2,bottom+dp(4),r,r,paint);
                paint.setColor(0xff111418);c.drawRoundRect(x,top,right,bottom,r,r,paint);
                paint.setColor(down?AMBER:0xff2e333c);
                c.drawRoundRect(x+2,top,right-2,bottom-(down?2:edge),r,r,paint);
                paint.setColor(down?0xffffd090:0xff565c66);
                c.drawRect(x+dp(3),bottom-edge-dp(3),right-dp(3),bottom-edge-dp(2),paint);
            }
        }
    }
}
