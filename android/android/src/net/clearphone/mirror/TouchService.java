package net.clearphone.mirror;

import android.accessibilityservice.AccessibilityService;
import android.accessibilityservice.GestureDescription;
import android.graphics.Path;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.view.accessibility.AccessibilityEvent;
import android.view.ViewConfiguration;

public final class TouchService extends AccessibilityService {
    private static volatile TouchService now;
    private final Handler main=new Handler(Looper.getMainLooper());
    private GestureDescription.StrokeDescription chain;
    private float cx,cy,tx,ty;
    private boolean down,pending,closeAtEnd,leased;
    private long lastUpdate,startedAt;
    private int dragEpoch;
    private boolean tapping;
    private final java.util.ArrayDeque<Stroke> strokes=new java.util.ArrayDeque<>();
    private static final class Stroke{
        final float[] xy;final int timeMs,epoch;final long time=SystemClock.uptimeMillis();
        Stroke(float[] xy,int timeMs,int epoch){this.xy=xy;this.timeMs=timeMs;this.epoch=epoch;}
    }
    static void swipe(double[] xy,int width,int height,int duration,int epoch){
        TouchService s=now;if(s==null)return;
        s.main.post(()->{
            if(now!=s||!MirrorService.acceptingTouch(epoch))return;
            ViewConfiguration vc=ViewConfiguration.get(s);
            StrokePlan plan=StrokePlan.swipe(xy,width,height,vc.getScaledTouchSlop(),ViewConfiguration.getLongPressTimeout(),duration);
            if(plan!=null)s.queueStroke(new Stroke(plan.xy,plan.duration,epoch));
        });
    }
    static void liveStart(float fromX,float fromY,float x,float y,int epoch,boolean drag){
        TouchService s=now;if(s==null)return;
        s.main.post(()->{
            if(now!=s||!MirrorService.acceptingTouch(epoch)||s.tapping||s.pending||s.down||s.chain!=null)return;
            if(drag&&!StrokePlan.liveDelta(fromX,fromY,x,y,ViewConfiguration.get(s).getScaledTouchSlop()))return;
            s.dragEpoch=epoch;s.leased=true;s.down=true;s.closeAtEnd=false;
            s.cx=fromX;s.cy=fromY;s.tx=x;s.ty=y;
            s.lastUpdate=s.startedAt=SystemClock.uptimeMillis();
            // The first drag segment itself moves past slop; no preflight stationary down.
            s.drive();
        });
    }
    public static boolean available(){return now!=null;}
    static void send(String type,int x,int y,int epoch,boolean lease){
        TouchService s=now;
        if(s!=null)s.main.post(()->{if(now!=s||!MirrorService.acceptingTouch(epoch))return;
            if("tap".equals(type)||"hold".equals(type)){
                int duration="tap".equals(type)?45:StrokePlan.hold(ViewConfiguration.getLongPressTimeout());
                if(duration>0)s.queueStroke(new Stroke(new float[]{x,y},duration,epoch));return;
            }
            if("down".equals(type)&&!s.down&&!s.pending&&s.chain==null){s.dragEpoch=epoch;s.leased=lease;}
            if(s.dragEpoch==epoch){
                if("keep".equals(type)){if(s.down)s.lastUpdate=SystemClock.uptimeMillis();return;}
                s.input(type,x,y);
            }});
    }
    private void queueStroke(Stroke stroke){
        if(strokes.size()<6){strokes.add(stroke);playStroke();}
    }
    private void playStroke(){
        if(tapping||down||pending||chain!=null||now!=this)return;
        Stroke stroke=null;
        while(!strokes.isEmpty()){
            Stroke next=strokes.remove();
            if(SystemClock.uptimeMillis()-next.time<=250&&MirrorService.acceptingTouch(next.epoch)){stroke=next;break;}
        }
        if(stroke==null)return;
        Path path=new Path();path.moveTo(stroke.xy[0],stroke.xy[1]);
        for(int i=2;i<stroke.xy.length;i+=2)path.lineTo(stroke.xy[i],stroke.xy[i+1]);
        GestureDescription d=new GestureDescription.Builder()
                .addStroke(new GestureDescription.StrokeDescription(path,0,stroke.timeMs,false)).build();
        if(!MirrorService.acceptingTouch(stroke.epoch))return;
        tapping=true;
        GestureResultCallback callback=new GestureResultCallback(){
            @Override public void onCompleted(GestureDescription g){tapping=false;playStroke();}
            @Override public void onCancelled(GestureDescription g){tapping=false;playStroke();}
        };
        try{if(!dispatchGesture(d,callback,main)){tapping=false;playStroke();}}
        catch(RuntimeException e){tapping=false;strokes.clear();}
    }
    static void navigate(String action,int epoch){
        TouchService s=now;
        if(s==null)return;
        s.main.post(()->{
            if(now!=s||!MirrorService.acceptingTouch(epoch))return;
            int nav;
            switch(action){
                case "back":nav=GLOBAL_ACTION_BACK;break;
                case "home":nav=GLOBAL_ACTION_HOME;break;
                case "recents":nav=GLOBAL_ACTION_RECENTS;break;
                default:return;
            }
            s.input("cancel",0,0);
            if(!s.tapping&&MirrorService.acceptingTouch(epoch))s.performGlobalAction(nav);
        });
    }
    static void release(){
        TouchService s=now;
        if(s!=null)s.main.post(()->s.input("cancel",0,0));
    }
    @Override protected void onServiceConnected(){super.onServiceConnected();now=this;}
    @Override public void onAccessibilityEvent(AccessibilityEvent e){}
    @Override public void onInterrupt(){input("cancel",0,0);}
    @Override public void onDestroy(){if(now==this)now=null;super.onDestroy();}
    private void input(String type,int x,int y){
        lastUpdate=SystemClock.uptimeMillis();
        if("cancel".equals(type)){
            strokes.clear();
            if(down||chain!=null){tx=cx;ty=cy;closeAtEnd=true;drive();}
            return;
        }
        if(!MirrorService.acceptingTouch())return;
        if("down".equals(type)){
            if(tapping||down||pending||chain!=null)return;
            tx=cx=x;ty=cy=y;down=true;closeAtEnd=false;startedAt=lastUpdate;drive();
        }else if(down){
            tx=x;ty=y;
            if("up".equals(type))closeAtEnd=true;
            drive();
        }
    }
    private void drive(){
        if(pending||(!down&&chain==null))return;
        long time=SystemClock.uptimeMillis();
        if(!MirrorService.acceptingTouch(dragEpoch)||time-startedAt>15000||(leased&&time-lastUpdate>550)){tx=cx;ty=cy;closeAtEnd=true;}
        boolean continuing=!closeAtEnd;
        Path path=new Path();path.moveTo(cx,cy);
        path.lineTo(tx,ty);
        try{
            GestureDescription.StrokeDescription next=chain==null?
                    new GestureDescription.StrokeDescription(path,0,16,continuing):
                    chain.continueStroke(path,0,16,continuing);
            pending=true;cx=tx;cy=ty;
            GestureDescription d=new GestureDescription.Builder().addStroke(next).build();
            boolean ok=dispatchGesture(d,new GestureResultCallback(){
                @Override public void onCompleted(GestureDescription g){
                    pending=false;
                    if(continuing){chain=next;drive();}
                    else{chain=null;down=false;closeAtEnd=false;playStroke();}
                }
                @Override public void onCancelled(GestureDescription g){reset();playStroke();}
            }, main);
            if(!ok)reset();
        }catch(RuntimeException e){reset();}
    }
    private void reset(){pending=false;chain=null;down=false;closeAtEnd=false;}
}
