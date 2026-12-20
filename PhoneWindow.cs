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
    [DllImport("user32.dll")] static extern bool IsWindow(IntPtr w);
    [DllImport("user32.dll")] static extern bool IsIconic(IntPtr w);
    [DllImport("user32.dll")] static extern bool IsZoomed(IntPtr w);
    [DllImport("user32.dll")] static extern bool ShowWindowAsync(IntPtr w,int command);
    [DllImport("user32.dll")] static extern bool SetForegroundWindow(IntPtr w);
    [DllImport("user32.dll")] static extern bool SetWindowPos(IntPtr w, IntPtr z, int x,int y,int width,int height,uint flags);
    [DllImport("user32.dll")] static extern bool SetProcessDpiAwarenessContext(IntPtr ctx);
    [DllImport("user32.dll")] static extern uint GetDpiForWindow(IntPtr w);
    [DllImport("user32.dll")] static extern short GetAsyncKeyState(int key);
    [DllImport("user32.dll",EntryPoint="SetWindowLongPtrW")] static extern IntPtr SetOwner(IntPtr w,int index,IntPtr owner);
    readonly int pid;
    readonly string title;
    readonly System.Windows.Forms.Timer timer=new System.Windows.Forms.Timer();
    IntPtr target;
    bool opened,viewing;
    Rectangle setupBounds;
    string pending;
    volatile bool done;
    int hover=-1, lastWidth,lastHeight;
    Rectangle previous,reported,saved;
    int stable;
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
    void PlaceApp(){
        string command=Volatile.Read(ref pending);
        if(command==null)return;
        if(!opened){
            if(IsIconic(target)||IsZoomed(target)||!IsWindowVisible(target)){
                ShowWindowAsync(target,9); // SW_RESTORE, only during initial launch
                return;
            }
        }else if(!IsWindowVisible(target)||IsIconic(target))return;
        Rect r;if(!GetWindowRect(target,out r))return;
        if(Interlocked.CompareExchange(ref pending,null,command)!=command)return;
        if(opened&&(IsZoomed(target)||command=="OPEN"))return;
        var area=Screen.FromHandle(target).WorkingArea;
        double dpi=Math.Max(1,GetDpiForWindow(target)/96.0);
        int width=(int)Math.Round(434*dpi),height=(int)Math.Round(544*dpi);
        int cx=area.Left+area.Width/2,cy=area.Top+area.Height/2;
        if(command.StartsWith("VIEW ",StringComparison.Ordinal)){
            var parts=command.Split(' ');
            if(parts.Length!=3||!int.TryParse(parts[1],out width)||!int.TryParse(parts[2],out height))return;
            if(!viewing&&opened)setupBounds=Rectangle.FromLTRB(r.L,r.T,r.R,r.B);
            viewing=true;
            cx=(r.L+r.R)/2;cy=(r.T+r.B)/2;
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
        // Raise once on launch. Later size changes must preserve focus and Z order.
        if(opened){SetWindowPos(target,IntPtr.Zero,x,y,width,height,0x14);return;}
        // Windows may deny keyboard focus to a process launched by a background
        // service. Raise this window once and immediately restore normal Z order.
        if(!SetWindowPos(target,new IntPtr(-1),x,y,width,height,0x40))return;
        try{SetForegroundWindow(target);}
        finally{SetWindowPos(target,new IntPtr(-2),0,0,0,0,0x13);}
        opened=true;timer.Interval=180;
    }
    void Tick(object sender,EventArgs e){
        if(done){timer.Stop();Close();Application.ExitThread();return;}
        if(pid==0&&opened){
            // A minimized, hidden or reloading Chromium window still has an HWND.
            if(!IsWindow(target)){timer.Stop();Console.WriteLine("CLOSED");Application.ExitThread();return;}
            if(Volatile.Read(ref pending)==null||!Match(target))return;
        }
        if(!Match(target)){
            target=IntPtr.Zero;
            EnumWindows(delegate(IntPtr win,IntPtr unused){if(!Match(win))return true;target=win;return false;},IntPtr.Zero);
            if(target!=IntPtr.Zero&&pid!=0)SetOwner(Handle,-8,target);
        }
        if(pid==0){if(target!=IntPtr.Zero)PlaceApp();return;}
        if(target==IntPtr.Zero||!IsWindowVisible(target)||IsIconic(target)) {if(Visible)Hide();return;}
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
                    Clamp(initial.Y,screen.Top,screen.Bottom-sh-bar),sw,sh,0x14);
                return;
            }
        }
        if(IsZoomed(target)){
            // Keep the maximized frame, reserving space below its client area.
            int desired=area.Bottom-bar-origin.Y;
            if(desired>0&&c.B!=desired){
                SetWindowPos(target,IntPtr.Zero,r.L,r.T,r.R-r.L,r.B-r.T+desired-c.B,0x14);
                return;
            }
        }else if(GetAsyncKeyState(1)>=0){
            h=Math.Min(h,area.Height-bar);w=Math.Min(w,area.Width);
            int left=Clamp(r.L,area.Left,area.Right-w),top=Clamp(r.T,area.Top,area.Bottom-bar-h);
            if(left!=r.L||top!=r.T||w!=r.R-r.L||h!=r.B-r.T){SetWindowPos(target,IntPtr.Zero,left,top,w,h,0x14);return;}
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
        // scrcpy centers the image inside the client area in letterbox mode.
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

