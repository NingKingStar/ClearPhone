package net.clearphone.mirror;

public final class StrokePlanTest {
    private static void check(boolean pass){if(!pass)throw new AssertionError();}
    public static void main(String[] args){
        double[] path={0.10,0.20,0.101,0.201,0.102,0.202,0.2,0.30,0.2,0.30,0.65,0.6};
        StrokePlan p=StrokePlan.swipe(path,1001,2001,12,500,800);
        check(p!=null&&p.duration==230&&p.xy.length==6);
        check(p.xy[0]==100&&p.xy[1]==400&&p.xy[2]==200&&p.xy[3]==600&&p.xy[4]==650&&p.xy[5]==1200);
        check(StrokePlan.swipe(new double[]{0.5,0.5,0.501,0.5},1001,2001,12,500,100)==null);
        check(StrokePlan.swipe(new double[]{0.5,0.5,Double.NaN,0.5},1001,2001,12,500,100)==null);
        check(StrokePlan.swipe(new double[]{0.5,0.5,1.01,0.5},1001,2001,12,500,100)==null);
        check(StrokePlan.swipe(new double[66],1001,2001,12,500,100)==null);
        check(StrokePlan.swipe(path,1001,2001,12,100,300).duration==60);
        check(StrokePlan.swipe(path,1001,2001,12,500,5).duration==38);
        check(StrokePlan.hold(500)==580&&StrokePlan.hold(2500)==0);
        check(!StrokePlan.liveDelta(5,5,5,5,8)&&!StrokePlan.liveDelta(5,5,14,5,8));
        check(StrokePlan.liveDelta(5,5,15,5,8)&&!StrokePlan.liveDelta(Float.NaN,5,30,5,8));
        System.out.println("Android stroke geometry/timing: 11 cases passed");
    }
}
