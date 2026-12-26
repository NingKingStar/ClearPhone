#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
ECJ="$1"
W="$(mktemp -d)"
trap 'rm -rf -- "$W"' EXIT
mkdir -p "$W"/{android/accessibilityservice,android/view/accessibility,android/os,android/graphics,net/clearphone/mirror}
cat > "$W/android/os/SystemClock.java" <<'JAVA'
package android.os;
public class SystemClock {public static long now;public static long uptimeMillis(){return now;}}
JAVA
cat > "$W/android/os/Looper.java" <<'JAVA'
package android.os;
public class Looper {public static Looper getMainLooper(){return new Looper();}}
JAVA
cat > "$W/android/os/Handler.java" <<'JAVA'
package android.os;
public class Handler {
 public static Runnable timer;
 public boolean postDelayed(Runnable r,long delay){timer=r;return true;}
 public void removeCallbacks(Runnable r){if(timer==r)timer=null;}
 public Handler(Looper l){} public boolean post(Runnable r){r.run();return true;}}
JAVA
cat > "$W/android/view/ViewConfiguration.java" <<'JAVA'
package android.view;
public class ViewConfiguration {
 public static ViewConfiguration get(Object context){return new ViewConfiguration();}
 public int getScaledTouchSlop(){return 12;}
 public static int getLongPressTimeout(){return 500;}
}
JAVA
cat > "$W/android/view/accessibility/AccessibilityEvent.java" <<'JAVA'
package android.view.accessibility;
public class AccessibilityEvent {}
JAVA
cat > "$W/android/graphics/Path.java" <<'JAVA'
package android.graphics;
public class Path {public float x,y;public void moveTo(float a,float b){x=a;y=b;}public void lineTo(float a,float b){x=a;y=b;}}
JAVA
cat > "$W/android/accessibilityservice/GestureDescription.java" <<'JAVA'
package android.accessibilityservice;
import android.graphics.Path;
public class GestureDescription {
 public final StrokeDescription stroke;
 private GestureDescription(StrokeDescription s){stroke=s;}
 public static class StrokeDescription {
  public final Path path;
  public final boolean continuing;
  public final long duration;
  public StrokeDescription(Path p,long start,long length,boolean renew){path=p;duration=length;continuing=renew;}
  public StrokeDescription continueStroke(Path p,long start,long length,boolean renew){return new StrokeDescription(p,start,length,renew);}
 }
 public static class Builder {
  private StrokeDescription s;
  public Builder addStroke(StrokeDescription value){s=value;return this;}
  public GestureDescription build(){return new GestureDescription(s);}
 }
}
JAVA
cat > "$W/android/accessibilityservice/AccessibilityService.java" <<'JAVA'
package android.accessibilityservice;
import android.os.Handler;
import android.os.SystemClock;
import android.view.accessibility.AccessibilityEvent;
public abstract class AccessibilityService {
 public static final int GLOBAL_ACTION_BACK=1,GLOBAL_ACTION_HOME=2,GLOBAL_ACTION_RECENTS=3;
 public GestureDescription dispatched; public GestureResultCallback receive; public int count,action;
 protected void onServiceConnected(){}
 public void onDestroy(){}
 public abstract void onAccessibilityEvent(AccessibilityEvent e);
 public abstract void onInterrupt();
 public boolean dispatchGesture(GestureDescription g,GestureResultCallback cb,Handler h){if(dispatched!=null)throw new AssertionError("parallel gestures");dispatched=g;receive=cb;count++;return true;}
 public boolean performGlobalAction(int a){action=a;return true;}
 public void simulateCompletion(long elapsed){GestureDescription g=dispatched;GestureResultCallback c=receive;dispatched=null;receive=null;SystemClock.now+=elapsed;c.onCompleted(g);}
 public static class GestureResultCallback {public void onCompleted(GestureDescription g){}public void onCancelled(GestureDescription g){}}
}
JAVA
cat > "$W/net/clearphone/mirror/MirrorService.java" <<'JAVA'
package net.clearphone.mirror;
class MirrorService {static void touchAvailabilityChanged(){}static boolean permitted=true;static boolean acceptingTouch(){return permitted;}static boolean acceptingTouch(int n){return permitted&&n==7;}}
JAVA
cat > "$W/net/clearphone/mirror/TouchSmoke.java" <<'JAVA'
package net.clearphone.mirror;
import android.os.SystemClock;
final class TouchSmoke {
 static void must(boolean v,String label){if(!v)throw new AssertionError(label);}
 public static void main(String[] args){
  TouchService s=new TouchService();s.onServiceConnected();
  TouchService.send("tap",11,12,7,false);
  must(s.dispatched!=null&&!s.dispatched.stroke.continuing&&s.dispatched.stroke.duration==22,"atomic tap 22ms");
  s.simulateCompletion(45);must(s.dispatched==null&&s.count==1,"tap doesn't chain");
  TouchService.send("tap",0,0,8,false);must(s.count==1,"old epoch never dispatches");
  TouchService.send("down",10,10,7,true);must(s.dispatched.stroke.continuing&&s.dispatched.stroke.duration==24,"drag starts once");
  TouchService.send("move",22,33,7,false);s.simulateCompletion(16);
  must(s.dispatched.stroke.path.x==22,"latest motion");
  TouchService.send("up",31,38,7,false);s.simulateCompletion(16);
  must(!s.dispatched.stroke.continuing&&s.dispatched.stroke.path.x==31,"up stops at final position");
  s.simulateCompletion(16);must(s.dispatched==null,"no repeat after release");
  TouchService.send("down",20,25,7,true);
  SystemClock.now+=425;TouchService.send("keep",0,0,7,false);
  s.simulateCompletion(24);must(s.dispatched==null&&android.os.Handler.timer!=null,"stationary hold waits for lease");
  SystemClock.now+=400;android.os.Handler.timer.run();must(s.dispatched==null,"renewed lease");
  SystemClock.now+=160;android.os.Handler.timer.run();must(!s.dispatched.stroke.continuing&&s.dispatched.stroke.path.x==20,"lost release has bounded lease stop");
  s.simulateCompletion(16);must(s.dispatched==null,"expired hold inactive");
  TouchService.send("down",12,15,7,true);TouchService.send("move",53,72,7,false);
  MirrorService.permitted=false;TouchService.release();s.simulateCompletion(16);
  must(!s.dispatched.stroke.continuing&&s.dispatched.stroke.path.x==12,"revocation releases at prior point, not queued move");
  s.simulateCompletion(16);TouchService.send("tap",10,10,7,false);must(s.dispatched==null,"lock/revoke guards atomic tap");
  System.out.println("ok actual TouchService under mocked Android callbacks: atomic tap, latest move, ordered up, renewable hold, expired release, stale epoch and revoke");
 }
}
JAVA
java -jar "$ECJ" -source 17 -target 17 -proc:none -warn:none -d "$W/classes" $(find "$W" -name '*.java') "$ROOT/android/src/net/clearphone/mirror/TouchService.java" "$ROOT/android/src/net/clearphone/mirror/StrokePlan.java"
java -cp "$W/classes" net.clearphone.mirror.TouchSmoke
