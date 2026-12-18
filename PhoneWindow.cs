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
    delegate bool EnumProc(IntPtr win, IntPtr data);
    [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc proc, IntPtr data);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern int GetWindowText(IntPtr w,StringBuilder text,int cap);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr w,out int pid);
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr w,out Rect r);
    [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr w,out Rect r);
    [DllImport("user32.dll")] static extern bool ClientToScreen(IntPtr w,ref Point p);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr w);
    [DllImport("user32.dll")] static extern bool IsIconic(IntPtr w);
    [DllImport("user32.dll")] static extern bool IsZoomed(IntPtr w);
    [DllImport("user32.dll")] static extern bool SetWindowPos(IntPtr w, IntPtr z, int x,int y,int width,int height,uint flags);
    [DllImport("user32.dll")] static extern bool SetProcessDpiAwarenessContext(IntPtr ctx);
    [DllImport("user32.dll")] static extern uint GetDpiForWindow(IntPtr w);
    [DllImport("user32.dll")] static extern short GetAsyncKeyState(int key);
    [DllImport("user32.dll",EntryPoint="SetWindowLongPtrW")] static extern IntPtr SetOwner(IntPtr w,int index,IntPtr owner);
    readonly int pid;
    readonly string title;
    readonly System.Windows.Forms.Timer timer=new System.Windows.Forms.Timer();
    IntPtr target;
    string pending;
    volatile bool done;
    int hover=-1, lastWidth,lastHeight;
    double scale;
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
    static int Clamp(int x,int lo,int hi){return Math.Max(lo,Math.Min(x,hi));}
    void Tick(object sender,EventArgs e){
        if(done){timer.Stop();Close();Application.ExitThread();return;}
        if(pid==0&&Volatile.Read(ref pending)==null)return;
        if(!Match(target)){
            target=IntPtr.Zero;
            EnumWindows(delegate(IntPtr win,IntPtr unused){if(!Match(win))return true;target=win;return false;},IntPtr.Zero);
            if(target!=IntPtr.Zero&&pid!=0)SetOwner(Handle,-8,target);
        }
        if(target==IntPtr.Zero||!IsWindowVisible(target)||IsIconic(target)) {if(Visible)Hide();return;}
        Rect r,c;if(!GetWindowRect(target,out r)||!GetClientRect(target,out c)||c.R<1||c.B<1)return;
        var area=Screen.FromHandle(target).WorkingArea;
        scale=GetDpiForWindow(target)/96.0;
        int bar=(int)Math.Round(42*scale),gap=(int)Math.Round(8*scale),reserve=bar+gap;
        int w=r.R-r.L,h=r.B-r.T;
        if(pid==0){
            string size=Interlocked.Exchange(ref pending,null);if(size==null||IsZoomed(target))return;
            var parts=size.Split(' '); int width,height;
            if(parts.Length!=2||!int.TryParse(parts[0],out width)||!int.TryParse(parts[1],out height))return;
            width=Clamp(width,200,area.Width);height=Clamp(height,180,area.Height);
            SetWindowPos(target,IntPtr.Zero,Clamp(r.L,area.Left,area.Right-width),Clamp(r.T,area.Top,area.Bottom-height),width,height,0x14);
            return;
        }
        string dim=Interlocked.Exchange(ref pending,null);
        if(dim!=null){
            var pair=dim.Split(' ');int x,y;
            if(pair.Length==2&&int.TryParse(pair[0],out x)&&int.TryParse(pair[1],out y)&&x>0&&y>0){
                if(lastWidth==0||(x>y)!=(lastWidth>lastHeight)){
                    int dx=w-c.R,dy=h-c.B;
                    double ratio=Math.Min((area.Width*.95-dx)/x,(area.Height-dy-reserve-8.0)/y);
                    w=(int)Math.Round(x*ratio)+dx;h=(int)Math.Round(y*ratio)+dy;
                }
                lastWidth=x;lastHeight=y;
            }
        }
        var origin=new Point();ClientToScreen(target,ref origin);
        if(IsZoomed(target)){
            // Keep the maximized frame, reserving space below its client area.
            int desired=area.Bottom-reserve-origin.Y;
            if(desired>0&&c.B!=desired){
                SetWindowPos(target,IntPtr.Zero,r.L,r.T,r.R-r.L,r.B-r.T+desired-c.B,0x14);
                return;
            }
        }else if(GetAsyncKeyState(1)>=0){
            h=Math.Min(h,area.Height-reserve);w=Math.Min(w,area.Width);
            int left=Clamp(r.L,area.Left,area.Right-w),top=Clamp(r.T,area.Top,area.Bottom-reserve-h);
            if(left!=r.L||top!=r.T||w!=r.R-r.L||h!=r.B-r.T){SetWindowPos(target,IntPtr.Zero,left,top,w,h,0x14);return;}
        }
        if(lastWidth==0)return;
        // scrcpy centers the image inside the client area in letterbox mode.
        double fit=Math.Min((double)c.R/lastWidth,(double)c.B/lastHeight);
        int widthPx=(int)Math.Round(lastWidth*fit),heightPx=(int)Math.Round(lastHeight*fit);
        var bounds=new Rectangle(origin.X+(c.R-widthPx)/2,origin.Y+(c.B-heightPx)/2+heightPx+gap,widthPx,bar);
        if(Bounds!=bounds){
            bool resized=Size!=bounds.Size;Bounds=bounds;
            if(resized){
                int d=Math.Min(Math.Min(Width,Height),(int)Math.Round(30*scale));
                if(d<1)return;
                using(var path=new GraphicsPath()){
                    path.AddArc(0,0,d,d,180,90);path.AddArc(Width-d,0,d,d,270,90);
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
        int id;if(args.Length!=2||!int.TryParse(args[0],out id)||id<0||args[1].Length<10)return;
        SetProcessDpiAwarenessContext(new IntPtr(-4));
        using(var window=new PhoneWindow(id,args[1]))Application.Run();
    }
}

