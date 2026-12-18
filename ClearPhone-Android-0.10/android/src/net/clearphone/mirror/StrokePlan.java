package net.clearphone.mirror;

/** Pure preview geometry and timing: one release stroke, never a continuation. */
final class StrokePlan {
    final float[] xy;
    final int duration;
    private StrokePlan(float[] xy,int duration){this.xy=xy;this.duration=duration;}
    static StrokePlan swipe(double[] raw,int width,int height,int slop,int timeout,int requested){
        if(raw==null||raw.length<4||raw.length>64||(raw.length&1)!=0||width<2||height<2||
           timeout<70||requested<1||requested>10000)return null;
        float[] px=new float[raw.length];
        for(int i=0;i<raw.length;i++){
            double v=raw[i];if(!Double.isFinite(v)||v<0||v>1)return null;
            px[i]=(float)(v*((i&1)==0?width-1:height-1));
        }
        // Drop the near-stationary lead so the very first segment leaves touch slop.
        double threshold=Math.max(2,Math.max(1,slop)*1.35);
        int start=2;
        while(start<px.length&&Math.hypot(px[start]-px[0],px[start+1]-px[1])<threshold)start+=2;
        if(start==px.length)return null;
        float[] points=new float[2+px.length-start];
        points[0]=px[0];points[1]=px[1];
        int n=2;
        for(int i=start;i<px.length;i+=2){
            if(Math.hypot(px[i]-points[n-2],px[i+1]-points[n-1])>=0.5){
                points[n++]=px[i];points[n++]=px[i+1];
            }
        }
        int cap=Math.min(230,(int)(timeout*0.60));
        return new StrokePlan(java.util.Arrays.copyOf(points,n),Math.min(cap,Math.max(38,requested)));
    }
    static boolean liveDelta(float ax,float ay,float bx,float by,int slop){
        return Float.isFinite(ax)&&Float.isFinite(ay)&&Float.isFinite(bx)&&Float.isFinite(by)
            &&Math.hypot(bx-ax,by-ay)>=1.25*Math.max(1,slop);
    }
    static int hold(int timeout){return timeout<=0||timeout>2400?0:timeout+80;}
}
