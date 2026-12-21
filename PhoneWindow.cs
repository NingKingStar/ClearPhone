// Build with the .NET Framework 4.x compiler on Windows x64.
using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using System.Windows.Forms;

sealed class PhoneWindow : Form {
    [StructLayout(LayoutKind.Sequential)] struct Rect { public int L,T,R,B; }
    [StructLayout(LayoutKind.Sequential)] struct CursorPoint { public int X,Y; }
    delegate bool EnumProc(IntPtr win, IntPtr data);
    [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc proc, IntPtr data);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern int GetWindowText(IntPtr w,StringBuilder text,int cap);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr w,out int pid);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr w,out uint pid);
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr w,out Rect r);
    [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr w,out Rect r);
    [DllImport("user32.dll")] static extern bool ClientToScreen(IntPtr w,ref Point p);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr w);
    [DllImport("user32.dll")] static extern bool IsWindow(IntPtr w);
    [DllImport("user32.dll")] static extern bool IsIconic(IntPtr w);
    [DllImport("user32.dll")] static extern bool IsZoomed(IntPtr w);
    [DllImport("user32.dll")] static extern bool ShowWindowAsync(IntPtr w,int command);
    [DllImport("user32.dll")] static extern bool SetForegroundWindow(IntPtr w);
    [DllImport("user32.dll")] static extern bool BringWindowToTop(IntPtr w);
    [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] static extern IntPtr GetAncestor(IntPtr w,uint flags);
    [DllImport("user32.dll")] static extern bool AttachThreadInput(uint from,uint to,bool attach);
    [DllImport("kernel32.dll")] static extern uint GetCurrentThreadId();
    [DllImport("user32.dll")] static extern bool SetWindowPos(IntPtr w, IntPtr z, int x,int y,int width,int height,uint flags);
    [DllImport("user32.dll")] static extern bool SetProcessDpiAwarenessContext(IntPtr ctx);
    [DllImport("user32.dll")] static extern uint GetDpiForWindow(IntPtr w);
    [DllImport("user32.dll")] static extern short GetAsyncKeyState(int key);
    [DllImport("user32.dll")] static extern bool GetCursorPos(out CursorPoint point);
    [DllImport("user32.dll")] static extern int SetWindowRgn(IntPtr w,IntPtr region,bool redraw);
    [DllImport("gdi32.dll")] static extern IntPtr CreateRoundRectRgn(int left,int top,int right,int bottom,int width,int height);
    [DllImport("gdi32.dll")] static extern bool DeleteObject(IntPtr obj);
    [DllImport("user32.dll",EntryPoint="SetWindowLongPtrW")] static extern IntPtr SetOwner(IntPtr w,int index,IntPtr owner);
    [DllImport("user32.dll")] static extern bool PostMessage(IntPtr w,uint message,IntPtr wParam,IntPtr lParam);
    const uint SWP_NOSIZE=0x1,SWP_NOMOVE=0x2,SWP_NOZORDER=0x4,SWP_NOACTIVATE=0x10,SWP_SHOWWINDOW=0x40;
    const uint WM_CLOSE=0x0010;
    const int SW_SHOW=5,SW_MINIMIZE=6,SW_RESTORE=9;

    readonly int pid;
    readonly string title;
    readonly System.Windows.Forms.Timer timer=new System.Windows.Forms.Timer();
    IntPtr target;
    bool opened,viewing,pinned;
    Rectangle setupBounds;
    string pending;
    volatile bool done;
    int hover=-1, lastWidth,lastHeight;
    Rectangle previous,reported,saved;
    int stable;
    double scale;
    Rectangle appRegion;
    bool hasRegion;
    readonly string[] actions={"recents","home","back"};
    protected override bool ShowWithoutActivation {get{return true;}}
    protected override CreateParams CreateParams {get{var p=base.CreateParams;p.ExStyle|=0x08000080;return p;}}
    PhoneWindow(int id,string name){
        pid=id; title=name; Text="ClearPhone Navigation"; ShowInTaskbar=false;
        FormBorderStyle=FormBorderStyle.None; DoubleBuffered=true;
        BackColor=Color.FromArgb(27,27,31); Cursor=Cursors.Hand;
        timer.Interval=pid==0?90:32; timer.Tick+=Tick;
        var reader=new Thread(Read); reader.IsBackground=true; reader.Start();timer.Start();
    }
    void Read(){
        try{string line;while((line=Console.ReadLine())!=null)Interlocked.Exchange(ref pending,line);}finally{done=true;}
    }
    bool Match(IntPtr w){
        if(w==IntPtr.Zero)return false;
        int id;GetWindowThreadProcessId(w,out id);if(pid!=0&&id!=pid)return false;
        var text=new StringBuilder(320);GetWindowText(w,text,text.Capacity);
        string t=text.ToString();return t==title||(pid==0&&t.StartsWith(title+" - ",StringComparison.Ordinal));
    }
    IntPtr FindTarget(){
        IntPtr best=IntPtr.Zero;long bestScore=long.MinValue;
        EnumWindows(delegate(IntPtr win,IntPtr unused){
            if(!Match(win))return true;
            Rect r;if(!GetWindowRect(win,out r))return true;
            int w=r.R-r.L,h=r.B-r.T;
            if(!IsIconic(win)&&(w<120||h<80))return true;
            bool visible=IsWindowVisible(win),iconic=IsIconic(win);
            long area=w>0&&h>0?Math.Min(100000000L,(long)w*h/100):0;
            long score=(visible?1000000000L:0)+(iconic?-400000000L:0)+area;
            if(score>bestScore){bestScore=score;best=win;}
            return true;
        },IntPtr.Zero);
        return best;
    }
    static int Clamp(int x,int lo,int hi){return Math.Max(lo,Math.Min(x,hi));}
    bool ApplyRegion(Rectangle wanted){
        if(target==IntPtr.Zero)return false;
        var area=(hasRegion?Screen.FromRectangle(appRegion):Screen.FromHandle(target)).WorkingArea;
        int width=Clamp(wanted.Width,200,area.Width),height=Clamp(wanted.Height,180,area.Height);
        int x=Clamp(wanted.X,area.Left,area.Right-width),y=Clamp(wanted.Y,area.Top,area.Bottom-height);
        Rect frame;if(!GetWindowRect(target,out frame))return false;
        int radius=Math.Max(8,(int)Math.Round(14*GetDpiForWindow(target)/96.0));
        // CreateRoundRectRgn takes the full corner-ellipse diameter, while CSS
        // border-radius describes the radius. Match the self-drawn 14px frame.
        IntPtr region=CreateRoundRectRgn(x-frame.L,y-frame.T,x+width-frame.L+1,y+height-frame.T+1,radius*2,radius*2);
        if(region==IntPtr.Zero)return false;
        if(SetWindowRgn(target,region,true)==0){DeleteObject(region);return false;}
        appRegion=new Rectangle(x,y,width,height);hasRegion=true;
        if(!viewing)setupBounds=appRegion;
        return true;
    }
    void DragRegion(int startX,int startY){
        if(!hasRegion||target==IntPtr.Zero)return;
        int originX=appRegion.X,originY=appRegion.Y,width=appRegion.Width,height=appRegion.Height;
        var area=Screen.FromRectangle(appRegion).WorkingArea;
        while(GetAsyncKeyState(1)<0){
            CursorPoint point;if(GetCursorPos(out point)){
                int x=Clamp(originX+point.X-startX,area.Left,area.Right-width);
                int y=Clamp(originY+point.Y-startY,area.Top,area.Bottom-height);
                if(x!=appRegion.X||y!=appRegion.Y)ApplyRegion(new Rectangle(x,y,width,height));
            }
            Thread.Sleep(8);
        }
    }
    void ActivateWindow(){
        IntPtr foreground=GetForegroundWindow();uint ignored;
        uint foregroundThread=foreground!=IntPtr.Zero?GetWindowThreadProcessId(foreground,out ignored):0;
        uint targetThread=GetWindowThreadProcessId(target,out ignored);
        uint current=GetCurrentThreadId();
        bool joinedForeground=foregroundThread!=0&&foregroundThread!=current&&AttachThreadInput(current,foregroundThread,true);
        bool joinedTarget=targetThread!=0&&targetThread!=current&&AttachThreadInput(current,targetThread,true);
        try{BringWindowToTop(target);SetForegroundWindow(target);}
        finally{
            if(joinedTarget)AttachThreadInput(current,targetThread,false);
            if(joinedForeground)AttachThreadInput(current,foregroundThread,false);
        }
    }
    bool HandleAction(){
        string command=Volatile.Read(ref pending);
        bool drag=command!=null&&(command=="DRAG"||command.StartsWith("DRAG ",StringComparison.Ordinal));
        bool place=command!=null&&command.StartsWith("PLACE ",StringComparison.Ordinal);
        if(command!="MINIMIZE"&&command!="CLOSE"&&!drag&&!place)return false;
        if(Interlocked.CompareExchange(ref pending,null,command)!=command)return true;
        if(target==IntPtr.Zero)return true;
        if(command=="MINIMIZE")ShowWindowAsync(target,SW_MINIMIZE);
        else if(command=="CLOSE")PostMessage(target,WM_CLOSE,IntPtr.Zero,IntPtr.Zero);
        else if(drag){
            var parts=command.Split(' ');int x,y;
            if(parts.Length==3&&int.TryParse(parts[1],out x)&&int.TryParse(parts[2],out y))DragRegion(x,y);
            else {
                CursorPoint point;if(GetCursorPos(out point))DragRegion(point.X,point.Y);
            }
        }else if(place){
            var parts=command.Split(' ');int x,y;
            if(parts.Length==3&&int.TryParse(parts[1],out x)&&int.TryParse(parts[2],out y)&&hasRegion)
                ApplyRegion(new Rectangle(x,y,appRegion.Width,appRegion.Height));
        }
        return true;
    }
    void PlaceApp(){
        string command=Volatile.Read(ref pending);
        if(command==null)return;
        if(!opened){
            if(IsIconic(target)||!IsWindowVisible(target)){
                ShowWindowAsync(target,IsIconic(target)?SW_RESTORE:SW_SHOW);
                return;
            }
        }else if(!IsWindowVisible(target)||IsIconic(target))return;
        if(Interlocked.CompareExchange(ref pending,null,command)!=command)return;
        if(opened&&command=="OPEN")return;
        var area=Screen.FromHandle(target).WorkingArea;
        double dpi=Math.Max(1,GetDpiForWindow(target)/96.0);
        int width=(int)Math.Round(434*dpi),height=(int)Math.Round(544*dpi);
        int cx=area.Left+area.Width/2,cy=area.Top+area.Height/2;
        if(command.StartsWith("VIEW ",StringComparison.Ordinal)){
            var parts=command.Split(' ');
            if(parts.Length!=3||!int.TryParse(parts[1],out width)||!int.TryParse(parts[2],out height))return;
            if(!viewing&&hasRegion)setupBounds=appRegion;
            viewing=true;
            if(hasRegion){cx=appRegion.X+appRegion.Width/2;cy=appRegion.Y+appRegion.Height/2;}
        }else if(opened){
            if(!viewing||command!="SETUP")return;
            viewing=false;
            if(!setupBounds.IsEmpty){
                area=Screen.FromRectangle(setupBounds).WorkingArea;
                width=setupBounds.Width;height=setupBounds.Height;
                cx=setupBounds.Left+width/2;cy=setupBounds.Top+height/2;
            }
        }
        width=Clamp(width,200,area.Width);height=Clamp(height,180,area.Height);
        int x=Clamp(cx-width/2,area.Left,area.Right-width),y=Clamp(cy-height/2,area.Top,area.Bottom-height);
        if(opened){
            ApplyRegion(new Rectangle(x,y,width,height));
            return;
        }
        // A newly launched Chromium window may be denied foreground activation.
        // Clip the full-screen kiosk window, raise it once, then restore the normal Z order.
        if(!ApplyRegion(new Rectangle(x,y,width,height)))return;
        if(!SetWindowPos(target,new IntPtr(-1),0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_SHOWWINDOW))return;
        pinned=true;
        try{ActivateWindow();}catch{}
        opened=true;timer.Interval=180;
    }
    void Tick(object sender,EventArgs e){
        if(done){timer.Stop();Close();Application.ExitThread();return;}
        if(pid==0&&opened&&!IsWindow(target)){
            timer.Stop();Console.WriteLine("CLOSED");Application.ExitThread();return;
        }
        if(target!=IntPtr.Zero&&!Match(target)){
            target=IntPtr.Zero;
        }
        if(target==IntPtr.Zero){
            target=FindTarget();
            if(target!=IntPtr.Zero&&pid!=0)SetOwner(Handle,-8,target);
        }
        if(pid==0){
            if(target==IntPtr.Zero)return;
            if(pinned){
                IntPtr foreground=GetForegroundWindow();
                if(foreground==target||GetAncestor(foreground,2)==target){
                    pinned=false;
                    SetWindowPos(target,new IntPtr(-2),0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
                }
            }
            while(HandleAction()){}
            PlaceApp();
            return;
        }
        if(target==IntPtr.Zero||!IsWindowVisible(target)||IsIconic(target)){if(Visible)Hide();return;}
        Rect r,c;if(!GetWindowRect(target,out r)||!GetClientRect(target,out c)||c.R<1||c.B<1)return;
        var area=Screen.FromHandle(target).WorkingArea;
        scale=GetDpiForWindow(target)/96.0;
        int bar=(int)Math.Round(42*scale);
        int w=r.R-r.L,h=r.B-r.T;
        string dim=Interlocked.Exchange(ref pending,null);
        if(dim!=null){
            var pair=dim.Split(' ');int x,y;
            if(pair.Length==2&&int.TryParse(pair[0],out x)&&int.TryParse(pair[1],out y)&&x>0&&y>0){
                if(lastWidth==0||(x>y)!=(lastWidth>lastHeight)){
                    int dx=w-c.R,dy=h-c.B;
                    double ratio=Math.Min((area.Width*.95-dx)/x,(area.Height-dy-bar-8.0)/y);
                    w=(int)Math.Round(x*ratio)+dx;h=(int)Math.Round(y*ratio)+dy;
                }
                lastWidth=x;lastHeight=y;
            }
        }
        var origin=new Point();ClientToScreen(target,ref origin);
        if(!saved.IsEmpty&&lastWidth>0){
            var initial=saved;saved=Rectangle.Empty;
            var screen=Screen.FromRectangle(initial).WorkingArea;
            int sw=Math.Min(initial.Width,screen.Width),sh=Math.Min(initial.Height,screen.Height-bar);
            if((sw>sh)==(lastWidth>lastHeight)){
                SetWindowPos(target,IntPtr.Zero,Clamp(initial.X,screen.Left,screen.Right-sw),
                    Clamp(initial.Y,screen.Top,screen.Bottom-sh-bar),sw,sh,SWP_NOZORDER|SWP_NOACTIVATE);
                return;
            }
        }
        if(IsZoomed(target)){
            int desired=area.Bottom-bar-origin.Y;
            if(desired>0&&c.B!=desired){
                SetWindowPos(target,IntPtr.Zero,r.L,r.T,r.R-r.L,r.B-r.T+desired-c.B,SWP_NOZORDER|SWP_NOACTIVATE);
                return;
            }
        }else if(GetAsyncKeyState(1)>=0){
            h=Math.Min(h,area.Height-bar);w=Math.Min(w,area.Width);
            int left=Clamp(r.L,area.Left,area.Right-w),top=Clamp(r.T,area.Top,area.Bottom-bar-h);
            if(left!=r.L||top!=r.T||w!=r.R-r.L||h!=r.B-r.T){SetWindowPos(target,IntPtr.Zero,left,top,w,h,SWP_NOZORDER|SWP_NOACTIVATE);return;}
        }
        if(lastWidth==0)return;
        if(!IsZoomed(target)&&GetAsyncKeyState(1)>=0){
            var current=Rectangle.FromLTRB(r.L,r.T,r.R,r.B);
            if(previous!=current){previous=current;stable=0;}
            else if(++stable==12&&current!=reported){
                reported=current;
                Console.WriteLine("bounds {0} {1} {2} {3}",r.L,r.T,w,h);
            }
        }
        double fit=Math.Min((double)c.R/lastWidth,(double)c.B/lastHeight);
        int widthPx=(int)Math.Round(lastWidth*fit),heightPx=(int)Math.Round(lastHeight*fit);
        var bounds=new Rectangle(origin.X+(c.R-widthPx)/2,origin.Y+(c.B-heightPx)/2+heightPx,widthPx,bar);
        if(Bounds!=bounds){
            bool resized=Size!=bounds.Size;Bounds=bounds;
            if(resized){
                int d=Math.Min(Math.Min(Width,Height),(int)Math.Round(30*scale));
                if(d<1)return;
                using(var path=new GraphicsPath()){
                    path.AddLine(0,0,Width,0);
                    path.AddArc(Width-d,Height-d,d,d,0,90);path.AddArc(0,Height-d,d,d,90,90);path.CloseFigure();
                    Region=new Region(path);
                }
                Invalidate();
            }
        }
        if(!Visible)Show();
    }
    int Hit(int x){return Clamp(x*3/Math.Max(1,Width),0,2);}
    protected override void OnMouseMove(MouseEventArgs e){int n=Hit(e.X);if(n!=hover){hover=n;Invalidate();}}
    protected override void OnMouseLeave(EventArgs e){hover=-1;Invalidate();}
    protected override void OnMouseClick(MouseEventArgs e){
        if(!Match(target)||IsIconic(target)||!IsWindowVisible(target))return;
        if(e.Button==MouseButtons.Left)Console.WriteLine(actions[Hit(e.X)]);
        if(e.Button==MouseButtons.Right)Console.WriteLine("settings");
    }
    protected override void OnPaint(PaintEventArgs e){
        var g=e.Graphics;g.SmoothingMode=SmoothingMode.AntiAlias;
        if(hover>=0)using(var b=new SolidBrush(Color.FromArgb(49,49,54)))g.FillRectangle(b,hover*Width/3,0,Width/3,Height);
        using(var line=new Pen(Color.FromArgb(57,57,61)))for(int i=1;i<3;i++)g.DrawLine(line,i*Width/3,Height/3,i*Width/3,2*Height/3);
        float a=(float)(5.4*scale),x=Width/6f,y=Height/2f;
        using(var p=new Pen(Color.FromArgb(231,237,245),(float)(1.55*scale))){
            p.LineJoin=LineJoin.Round;g.DrawRectangle(p,x-a,y-a,2*a,2*a);
            g.DrawEllipse(p,x*3-a,y-a,2*a,2*a);
            g.DrawPolygon(p,new[]{new PointF(x*5+a,y-a),new PointF(x*5-a,y),new PointF(x*5+a,y+a)});
        }
    }
    [STAThread] static void Main(string[] args){
        int id;if((args.Length!=2&&args.Length!=6)||!int.TryParse(args[0],out id)||id<0||args[1].Length<10)return;
        SetProcessDpiAwarenessContext(new IntPtr(-4));
        using(var window=new PhoneWindow(id,args[1])){
            int x,y,w,h;
            if(id>0&&args.Length==6&&int.TryParse(args[2],out x)&&int.TryParse(args[3],out y)
                &&int.TryParse(args[4],out w)&&int.TryParse(args[5],out h)&&w>=120&&h>=120)
                window.saved=new Rectangle(x,y,w,h);
            Application.Run();
        }
    }
}
