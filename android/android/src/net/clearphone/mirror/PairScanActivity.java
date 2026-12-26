package net.clearphone.mirror;

import android.Manifest;
import android.app.Activity;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.ImageFormat;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.hardware.Camera;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.Looper;
import android.os.SystemClock;
import android.text.InputType;
import android.view.Gravity;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowManager;
import android.view.inputmethod.EditorInfo;
import android.widget.Button;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.TextView;

import com.google.zxing.BinaryBitmap;
import com.google.zxing.PlanarYUVLuminanceSource;
import com.google.zxing.common.HybridBinarizer;
import com.google.zxing.qrcode.QRCodeReader;

import java.util.List;

@SuppressWarnings("deprecation")
public final class PairScanActivity extends Activity implements SurfaceHolder.Callback {
    static final String DATA="net.clearphone.mirror.localPairQr";
    static final String EXTRA_PASTE="net.clearphone.mirror.pasteMode";
    private static final int CAMERA_PERMISSION=541;
    private static final int DARK=PlatinumUi.STAGE;
    private static final int DARK_TOP=PlatinumUi.STAGE_TOP;
    private static final int SURFACE=PlatinumUi.SURFACE;
    private static final int LIGHT=PlatinumUi.LIGHT;
    private static final int INK=PlatinumUi.INK;
    private static final int MUTED=PlatinumUi.MUTED;
    private static final int FAINT=PlatinumUi.FAINT;
    private static final int HAIR=PlatinumUi.HAIR_STRONG;
    private static final int ON_DARK=PlatinumUi.ON_DARK;
    private static final int ON_DARK_MUTED=PlatinumUi.ON_DARK_MUTED;
    private static final int RED=PlatinumUi.RED;

    private final Handler ui=new Handler(Looper.getMainLooper());
    private HandlerThread worker;
    private Handler decoder;
    private SurfaceHolder preview;
    private SurfaceView surfaceView;
    private ScanOverlay overlay;
    private Camera camera;
    private TextView status;
    private TextView pasteError;
    private EditText pasteField;
    private Button scanTab;
    private Button pasteTab;
    private ImageView flashButton;
    private Button permissionButton;
    private LinearLayout scanPanel;
    private LinearLayout pastePanel;
    private LinearLayout panels;
    private int width,height,generation,cameraId=-1;
    private boolean running;
    private boolean scanMode=true;
    private boolean torch;
    private boolean hasTorch;
    private boolean accepted;

    @Override protected void onCreate(Bundle state){
        super.onCreate(state);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_SECURE|WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        getWindow().setStatusBarColor(DARK);
        getWindow().setNavigationBarColor(DARK);
        getWindow().getDecorView().setSystemUiVisibility(0);
        startDecoderThread();

        FrameLayout root=new FrameLayout(this);
        root.setBackgroundColor(DARK);
        surfaceView=new SurfaceView(this);
        surfaceView.getHolder().addCallback(this);
        root.addView(surfaceView,new FrameLayout.LayoutParams(-1,-1));
        overlay=new ScanOverlay(this);
        root.addView(overlay,new FrameLayout.LayoutParams(-1,-1));

        FrameLayout shell=new FrameLayout(this);
        root.addView(shell,new FrameLayout.LayoutParams(-1,-1));
        if(Build.VERSION.SDK_INT>=30){
            shell.setOnApplyWindowInsetsListener((view,insets)->{
                android.graphics.Insets bars=insets.getInsets(
                        WindowInsets.Type.systemBars()|WindowInsets.Type.displayCutout());
                view.setPadding(bars.left,bars.top,bars.right,bars.bottom);
                return insets;
            });
        }

        LinearLayout top=new LinearLayout(this);
        top.setOrientation(LinearLayout.VERTICAL);
        top.setPadding(dp(16),dp(10),dp(16),dp(14));
        FrameLayout.LayoutParams topParams=new FrameLayout.LayoutParams(-1,-2,Gravity.TOP);
        shell.addView(top,topParams);

        LinearLayout heading=new LinearLayout(this);
        heading.setGravity(Gravity.CENTER_VERTICAL);
        ImageView back=darkCircleButton(PlatinumUi.GlyphDrawable.BACK,"返回轻投屏连接页");
        back.setOnClickListener(v->finish());
        heading.addView(back,new LinearLayout.LayoutParams(dp(42),dp(42)));
        TextView title=text("扫描或粘贴配对码",16,ON_DARK,true);
        title.setGravity(Gravity.CENTER);
        heading.addView(title,new LinearLayout.LayoutParams(0,dp(42),1));
        flashButton=darkCircleButton(PlatinumUi.GlyphDrawable.FLASH,"打开相机手电筒");
        flashButton.setOnClickListener(v->toggleTorch());
        flashButton.setVisibility(View.GONE);
        heading.addView(flashButton,new LinearLayout.LayoutParams(dp(42),dp(42)));
        top.addView(heading,new LinearLayout.LayoutParams(-1,-2));

        LinearLayout tabs=new LinearLayout(this);
        tabs.setPadding(dp(4),dp(4),dp(4),dp(4));
        tabs.setBackground(PlatinumUi.surfaceRipple(this,
                round(0xD914171F,99,0x24FFFFFF),99,true));
        scanTab=tabButton("扫描电脑二维码");
        pasteTab=tabButton("粘贴配对码");
        scanTab.setOnClickListener(v->setMode(true));
        pasteTab.setOnClickListener(v->setMode(false));
        tabs.addView(scanTab,new LinearLayout.LayoutParams(0,dp(42),1));
        tabs.addView(pasteTab,new LinearLayout.LayoutParams(0,dp(42),1));
        FrameLayout.LayoutParams tabsParams=new FrameLayout.LayoutParams(-1,dp(50),Gravity.BOTTOM);
        tabsParams.leftMargin=dp(22);
        tabsParams.rightMargin=dp(22);
        tabsParams.bottomMargin=dp(16);

        FrameLayout.LayoutParams panelParams=new FrameLayout.LayoutParams(-1,-2,Gravity.BOTTOM);
        panelParams.leftMargin=dp(14);
        panelParams.rightMargin=dp(14);
        panelParams.bottomMargin=dp(78);
        panels=new LinearLayout(this);
        panels.setOrientation(LinearLayout.VERTICAL);
        panels.setPadding(dp(18),dp(18),dp(18),dp(18));
        shell.addView(panels,panelParams);
        shell.addView(tabs,tabsParams);

        scanPanel=new LinearLayout(this);
        scanPanel.setOrientation(LinearLayout.VERTICAL);
        status=text("将二维码完整放入取景框",13,ON_DARK,true);
        status.setGravity(Gravity.CENTER);
        scanPanel.addView(status,new LinearLayout.LayoutParams(-1,-2));
        TextView privacy=text("仅本机识别 · 不保存不上传",11,ON_DARK_MUTED,false);
        privacy.setGravity(Gravity.CENTER);
        privacy.setPadding(0,dp(7),0,dp(5));
        scanPanel.addView(privacy,new LinearLayout.LayoutParams(-1,-2));
        LinearLayout scanActions=new LinearLayout(this);
        scanActions.setGravity(Gravity.CENTER);
        permissionButton=outlineDarkButton("允许使用相机");
        permissionButton.setOnClickListener(v->requestCamera());
        permissionButton.setVisibility(View.GONE);
        LinearLayout.LayoutParams permissionParams=new LinearLayout.LayoutParams(dp(144),dp(40));
        permissionParams.leftMargin=dp(8);
        scanActions.addView(permissionButton,permissionParams);
        scanPanel.addView(scanActions,new LinearLayout.LayoutParams(-1,-2));
        panels.addView(scanPanel,new LinearLayout.LayoutParams(-1,-2));

        pastePanel=new LinearLayout(this);
        pastePanel.setOrientation(LinearLayout.VERTICAL);
        pastePanel.setVisibility(View.GONE);
        TextView pasteLabel=text("粘贴电脑配对码",17,INK,true);
        pastePanel.addView(pasteLabel,new LinearLayout.LayoutParams(-1,-2));
        TextView pasteHint=text("在电脑端选择「扫码连接」并复制 CP03R 配对码，再粘贴到下方。",12,MUTED,false);
        pasteHint.setLineSpacing(dp(2),1f);
        pasteHint.setPadding(0,dp(7),0,dp(3));
        pastePanel.addView(pasteHint,new LinearLayout.LayoutParams(-1,-2));
        pasteField=new EditText(this);
        pasteField.setTextSize(12);
        pasteField.setTextColor(INK);
        pasteField.setHintTextColor(FAINT);
        pasteField.setHint("以 CP03R| 开头的完整配对码");
        if(getIntent().getBooleanExtra("pc",false)){
            pasteHint.setText("请在电脑的「电脑直控」面板开启被控并扫描二维码。");
            pasteField.setHint("CPPC1|");
        }
        pasteField.setTypeface(Typeface.create("monospace",Typeface.NORMAL));
        pasteField.setInputType(InputType.TYPE_CLASS_TEXT|InputType.TYPE_TEXT_VARIATION_VISIBLE_PASSWORD
                |InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS|InputType.TYPE_TEXT_FLAG_MULTI_LINE);
        pasteField.setImportantForAutofill(View.IMPORTANT_FOR_AUTOFILL_NO);
        pasteField.setImeOptions(EditorInfo.IME_ACTION_DONE);
        pasteField.setGravity(Gravity.TOP|Gravity.START);
        pasteField.setPadding(dp(12),dp(10),dp(12),dp(10));
        pasteField.setMinHeight(dp(100));
        pasteField.setMaxLines(3);
        pasteField.setBackground(round(LIGHT,14,HAIR));
        pastePanel.addView(pasteField,new LinearLayout.LayoutParams(-1,dp(108)));
        pasteError=text("",11,RED,false);
        pasteError.setPadding(dp(2),dp(5),dp(2),dp(2));
        pasteError.setVisibility(View.INVISIBLE);
        pastePanel.addView(pasteError,new LinearLayout.LayoutParams(-1,-2));
        LinearLayout pasteActions=new LinearLayout(this);
        Button pasteButton=outlineButton("从剪贴板粘贴");
        pasteButton.setOnClickListener(v->pasteFromClipboard());
        LinearLayout.LayoutParams pasteParams=new LinearLayout.LayoutParams(0,dp(48),1);
        pasteParams.rightMargin=dp(4);
        pasteActions.addView(pasteButton,pasteParams);
        Button connect=primaryButton("核验指纹并连接");
        connect.setOnClickListener(v->acceptPasted());
        LinearLayout.LayoutParams connectParams=new LinearLayout.LayoutParams(0,dp(48),1);
        connectParams.leftMargin=dp(4);
        pasteActions.addView(connect,connectParams);
        pastePanel.addView(pasteActions,new LinearLayout.LayoutParams(-1,dp(48)));
        panels.addView(pastePanel,new LinearLayout.LayoutParams(-1,-2));

        setContentView(root);
        if (getIntent().getBooleanExtra(EXTRA_PASTE, false)) {
            setMode(false);
        } else {
            setMode(true);
            if(hasCameraPermission())start();
            else requestCamera();
        }
    }

    private void startDecoderThread(){
        worker=new HandlerThread("ClearPhone-QR");
        worker.start();
        decoder=new Handler(worker.getLooper());
    }

    private boolean hasCameraPermission(){
        return checkSelfPermission(Manifest.permission.CAMERA)==PackageManager.PERMISSION_GRANTED;
    }

    private void requestCamera(){
        if(!hasCameraPermission())requestPermissions(new String[]{Manifest.permission.CAMERA},CAMERA_PERMISSION);
    }

    @Override public void onRequestPermissionsResult(int req,String[] permissions,int[] results){
        super.onRequestPermissionsResult(req,permissions,results);
        if(req!=CAMERA_PERMISSION)return;
        if(results.length==1&&results[0]==PackageManager.PERMISSION_GRANTED){
            permissionButton.setVisibility(View.GONE);
            status.setText("将二维码完整放入取景框");
            start();
        }else{
            permissionButton.setVisibility(View.VISIBLE);
            status.setText("尚未允许相机权限");
        }
    }

    private void setMode(boolean scanning){
        scanMode=scanning;
        overlay.setVisibility(scanning?View.VISIBLE:View.GONE);
        overlay.setAnimating(scanning);
        surfaceView.setVisibility(scanning?View.VISIBLE:View.GONE);
        scanPanel.setVisibility(scanning?View.VISIBLE:View.GONE);
        pastePanel.setVisibility(scanning?View.GONE:View.VISIBLE);
        panels.setBackground(scanning?null:round(SURFACE,26,HAIR));
        panels.setPadding(dp(18),dp(18),dp(18),dp(18));
        scanTab.setTextColor(scanning?INK:0xB8FFFFFF);
        scanTab.setBackground(round(scanning?SURFACE:Color.TRANSPARENT,99,0));
        pasteTab.setTextColor(!scanning?INK:0xB8FFFFFF);
        pasteTab.setBackground(round(!scanning?SURFACE:Color.TRANSPARENT,99,0));
        if(scanning){
            start();
        }else{
            release();
            pasteField.requestFocus();
        }
    }

    private void toggleTorch(){
        if(camera==null||!hasTorch)return;
        Camera.Parameters parameters=camera.getParameters();
        List<String> modes=parameters.getSupportedFlashModes();
        if(modes==null||!modes.contains(Camera.Parameters.FLASH_MODE_TORCH))return;
        try{
            torch=!torch;
            parameters.setFlashMode(torch?Camera.Parameters.FLASH_MODE_TORCH:Camera.Parameters.FLASH_MODE_OFF);
            camera.setParameters(parameters);
            styleDarkCircle(flashButton,torch);
            flashButton.setContentDescription(torch?"关闭相机手电筒":"打开相机手电筒");
        }catch(RuntimeException e){
            torch=false;
            styleDarkCircle(flashButton,false);
            flashButton.setContentDescription("打开相机手电筒");
        }
    }

    private void pasteFromClipboard(){
        ClipboardManager clipboard=(ClipboardManager)getSystemService(Context.CLIPBOARD_SERVICE);
        if(clipboard==null||!clipboard.hasPrimaryClip())return;
        ClipData clip=clipboard.getPrimaryClip();
        if(clip==null||clip.getItemCount()==0)return;
        CharSequence value=clip.getItemAt(0).coerceToText(this);
        if(value!=null&&value.length()<=230){
            pasteField.setText(value.toString().trim());
            pasteField.setSelection(pasteField.length());
            pasteError.setVisibility(View.INVISIBLE);
        }else{
            showPasteError("剪贴板里没有可用的完整配对码。");
        }
    }

    private void acceptPasted(){
        String value=pasteField.getText().toString().trim();
        if(value.isEmpty()){
            showPasteError("请先粘贴电脑端显示的完整配对码。");
            return;
        }
        try{
            validate(value,getIntent().getBooleanExtra("pc",false));
            accept(value);
        }catch(IllegalArgumentException e){
            showPasteError("配对码格式不匹配。请确认复制了完整内容，而不是截图或其中一部分。");
        }
    }

    private void showPasteError(String message){
        pasteError.setText(message);
        pasteError.setVisibility(View.VISIBLE);
    }

    private void accept(String value){
        if(accepted)return;
        accepted=true;
        release();
        setResult(RESULT_OK,new Intent().putExtra(DATA,value));
        finish();
    }

    @Override protected void onResume(){super.onResume();running=true;if(overlay!=null)overlay.setAnimating(scanMode);if(scanMode)start();}
    @Override protected void onPause(){running=false;if(overlay!=null)overlay.setAnimating(false);release();super.onPause();}
    @Override protected void onDestroy(){release();if(worker!=null)worker.quitSafely();super.onDestroy();}
    @Override public void surfaceCreated(SurfaceHolder h){preview=h;start();}
    @Override public void surfaceChanged(SurfaceHolder h,int fmt,int w,int hgt){preview=h;start();}
    @Override public void surfaceDestroyed(SurfaceHolder h){preview=null;release();}

    private void start(){
        if(!scanMode||accepted||!running||camera!=null||preview==null||!preview.getSurface().isValid()||
                !hasCameraPermission())return;
        try{
            if(cameraId<0){
                Camera.CameraInfo info=new Camera.CameraInfo();
                for(int i=0;i<Camera.getNumberOfCameras();i++){
                    Camera.getCameraInfo(i,info);
                    if(info.facing==Camera.CameraInfo.CAMERA_FACING_BACK){cameraId=i;break;}
                }
            }
            if(cameraId<0)throw new IllegalStateException();
            Camera.CameraInfo info=new Camera.CameraInfo();
            Camera.getCameraInfo(cameraId,info);
            Camera c=Camera.open(cameraId);
            camera=c;
            Camera.Parameters p=c.getParameters();
            List<Camera.Size> sizes=p.getSupportedPreviewSizes();
            Camera.Size best=null;
            long cost=Long.MAX_VALUE;
            if(sizes!=null)for(Camera.Size s:sizes){
                long score=Math.abs((long)s.width*s.height-921600L);
                if(score<cost&&s.width>0&&s.height>0&&(long)s.width*s.height<=2500000L){
                    cost=score;best=s;
                }
            }
            if(best!=null)p.setPreviewSize(best.width,best.height);
            List<Integer> formats=p.getSupportedPreviewFormats();
            if(formats!=null&&!formats.contains(ImageFormat.NV21))throw new IllegalStateException();
            p.setPreviewFormat(ImageFormat.NV21);
            List<String> focus=p.getSupportedFocusModes();
            if(focus!=null&&focus.contains(Camera.Parameters.FOCUS_MODE_CONTINUOUS_PICTURE))
                p.setFocusMode(Camera.Parameters.FOCUS_MODE_CONTINUOUS_PICTURE);
            else if(focus!=null&&focus.contains(Camera.Parameters.FOCUS_MODE_AUTO))
                p.setFocusMode(Camera.Parameters.FOCUS_MODE_AUTO);
            List<String> flash=p.getSupportedFlashModes();
            hasTorch=flash!=null&&flash.contains(Camera.Parameters.FLASH_MODE_TORCH);
            if(hasTorch)p.setFlashMode(torch?Camera.Parameters.FLASH_MODE_TORCH:Camera.Parameters.FLASH_MODE_OFF);
            c.setParameters(p);
            Camera.Size actual=c.getParameters().getPreviewSize();
            width=actual.width;height=actual.height;
            if(width<=0||height<=0||(long)width*height>2500000L)throw new IllegalStateException();
            int rotation=getWindowManager().getDefaultDisplay().getRotation();
            int degrees=rotation==Surface.ROTATION_90?90:rotation==Surface.ROTATION_180?180:
                    rotation==Surface.ROTATION_270?270:0;
            c.setDisplayOrientation((info.orientation-degrees+360)%360);
            c.setPreviewDisplay(preview);
            c.startPreview();
            flashButton.setVisibility(hasTorch?View.VISIBLE:View.GONE);
            permissionButton.setVisibility(View.GONE);
            status.setText("将二维码完整放入取景框");
            next(c,generation);
        }catch(Exception e){
            release();
            flashButton.setVisibility(View.GONE);
            status.setText("不能打开本机后置相机，请改用粘贴配对码");
        }
    }

    private void next(Camera c,int gen){
        if(c!=camera||generation!=gen||!running||!scanMode||accepted)return;
        try{
            c.setOneShotPreviewCallback((bytes,source)->{
                if(c!=camera||gen!=generation||!running||!scanMode||accepted)return;
                int w=width,h=height;
                decoder.post(()->{
                    String result=decode(bytes,w,h,getIntent().getBooleanExtra("pc",false));
                    ui.post(()->{
                        if(c!=camera||gen!=generation||!running||!scanMode||accepted)return;
                        if(result!=null)accept(result);
                        else ui.postDelayed(()->next(c,gen),105);
                    });
                });
            });
        }catch(RuntimeException e){
            release();
            status.setText("相机已停止，请改用粘贴配对码");
        }
    }

    // No network I/O or screenshots: return only a strictly validated ClearPhone PC code.
    private static void validate(String value,boolean pc){
        if(pc)ReversePair.pc(value);else ReversePair.parse(value);
    }
    static String decode(byte[] yuv,int w,int h){return decode(yuv,w,h,false);}
    static String decode(byte[] yuv,int w,int h,boolean pc){
        if(yuv==null||w<=0||h<=0||(long)w*h>2500000L||(long)yuv.length<(long)w*h)return null;
        try{
            PlanarYUVLuminanceSource y=new PlanarYUVLuminanceSource(yuv,w,h,0,0,w,h,false);
            String text=new QRCodeReader().decode(new BinaryBitmap(new HybridBinarizer(y))).getText();
            validate(text,pc);
            return text;
        }catch(Exception e){
            return null;
        }
    }

    private void release(){
        generation++;
        Camera c=camera;
        camera=null;
        if(c==null)return;
        try{c.setPreviewCallback(null);}catch(RuntimeException ignored){}
        try{c.stopPreview();}catch(RuntimeException ignored){}
        try{c.release();}catch(RuntimeException ignored){}
    }

    private int dp(float value){
        return Math.round(value*getResources().getDisplayMetrics().density);
    }

    private TextView text(String value,int size,int color,boolean bold){
        TextView view=new TextView(this);
        view.setText(value);
        view.setTextSize(size);
        view.setTextColor(color);
        view.setTypeface(Typeface.create(bold?"sans-serif-medium":"sans-serif",Typeface.NORMAL));
        view.setLineSpacing(dp(2),1f);
        return view;
    }

    private GradientDrawable round(int color,int radius,int border){
        return PlatinumUi.round(this,color,radius,border);
    }

    private Button flatButton(String label,int color){
        Button button=new Button(this);
        button.setText(label);
        button.setTextColor(color);
        button.setTextSize(13);
        button.setAllCaps(false);
        button.setMinWidth(0);
        button.setMinimumWidth(0);
        button.setMinHeight(0);
        button.setMinimumHeight(0);
        button.setStateListAnimator(null);
        button.setPadding(dp(6),0,dp(6),0);
        button.setBackground(PlatinumUi.surfaceRipple(this,
                round(Color.TRANSPARENT,99,0),99,true));
        return button;
    }

    private Button tabButton(String label){
        Button button=flatButton(label,ON_DARK);
        button.setTextSize(13);
        button.setTypeface(Typeface.create("sans-serif-medium",Typeface.NORMAL));
        return button;
    }

    private Button outlineButton(String label){
        Button button=new Button(this);
        button.setText(label);
        button.setTextColor(INK);
        button.setTextSize(13);
        button.setTypeface(Typeface.create("sans-serif-medium",Typeface.NORMAL));
        button.setAllCaps(false);
        button.setMinHeight(dp(48));
        button.setMinimumHeight(dp(48));
        button.setStateListAnimator(null);
        button.setPadding(dp(10),dp(6),dp(10),dp(6));
        button.setBackground(PlatinumUi.buttonBackground(this,
                PlatinumUi.BUTTON_SECONDARY,true));
        return button;
    }

    private Button outlineDarkButton(String label){
        Button button=new Button(this);
        button.setText(label);
        button.setTextColor(ON_DARK);
        button.setTextSize(13);
        button.setTypeface(Typeface.create("sans-serif-medium",Typeface.NORMAL));
        button.setAllCaps(false);
        button.setMinHeight(dp(40));
        button.setMinimumHeight(dp(40));
        button.setStateListAnimator(null);
        button.setPadding(dp(12),0,dp(12),0);
        button.setBackground(PlatinumUi.surfaceRipple(this,
                round(0x1FFFFFFF,13,0x24FFFFFF),13,true));
        return button;
    }

    private Button primaryButton(String label){
        Button button=outlineButton(label);
        button.setTextColor(Color.WHITE);
        button.setBackground(PlatinumUi.buttonBackground(this,
                PlatinumUi.BUTTON_PRIMARY,true));
        return button;
    }

    private ImageView darkCircleButton(int glyph,String description){
        ImageView view=new ImageView(this);
        view.setImageDrawable(new PlatinumUi.GlyphDrawable(this,glyph,ON_DARK));
        view.setScaleType(ImageView.ScaleType.CENTER_INSIDE);
        view.setPadding(dp(9),dp(9),dp(9),dp(9));
        styleDarkCircle(view,false);
        view.setContentDescription(description);
        view.setClickable(true);
        view.setFocusable(true);
        return view;
    }

    private void styleDarkCircle(ImageView view,boolean active){
        view.setBackground(PlatinumUi.surfaceRipple(this,
                round(active?0x33997126:0x14FFFFFF,99,active?0x80997126:0x24FFFFFF),
                99,true));
    }

    private final class ScanOverlay extends View{
        private final Paint veil=new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint frame=new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint corners=new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint beam=new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint glow=new Paint(Paint.ANTI_ALIAS_FLAG);
        private boolean animating;
        private int beamLeft;
        private int beamWidth;
        ScanOverlay(Context context){
            super(context);
            veil.setColor(0x52000000);
            frame.setStyle(Paint.Style.STROKE);
            frame.setStrokeWidth(dp(1));
            frame.setColor(0x24FFFFFF);
            corners.setStyle(Paint.Style.STROKE);
            corners.setStrokeWidth(dp(2f));
            corners.setStrokeCap(Paint.Cap.ROUND);
            corners.setColor(0xEAF3F4F6);
            beam.setStyle(Paint.Style.FILL);
            glow.setStyle(Paint.Style.FILL);
            glow.setColor(0x14D5B06A);
            setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
        }
        void setAnimating(boolean value){
            animating=value;
            if(animating)postInvalidateOnAnimation();
        }
        @Override protected void onDraw(Canvas canvas){
            super.onDraw(canvas);
            float w=getWidth(),h=getHeight();
            float side=Math.min(w-dp(48),dp(244));
            float top=Math.max(dp(156),h*0.21f);
            top=Math.min(top,Math.max(dp(156),h-side-dp(200)));
            RectF hole=new RectF((w-side)/2,top,(w+side)/2,top+side);
            Path shade=new Path();
            shade.setFillType(Path.FillType.EVEN_ODD);
            shade.addRect(0,0,w,h,Path.Direction.CW);
            shade.addRoundRect(hole,dp(24),dp(24),Path.Direction.CCW);
            canvas.drawPath(shade,veil);
            canvas.drawRoundRect(hole,dp(24),dp(24),frame);
            float length=dp(24),r=dp(30);
            Path marks=new Path();
            marks.moveTo(hole.left,hole.top+r+length);marks.lineTo(hole.left,hole.top+r);
            marks.quadTo(hole.left,hole.top,hole.left+r,hole.top);marks.lineTo(hole.left+r+length,hole.top);
            marks.moveTo(hole.right-r-length,hole.top);marks.lineTo(hole.right-r,hole.top);
            marks.quadTo(hole.right,hole.top,hole.right,hole.top+r);marks.lineTo(hole.right,hole.top+r+length);
            marks.moveTo(hole.right,hole.bottom-r-length);marks.lineTo(hole.right,hole.bottom-r);
            marks.quadTo(hole.right,hole.bottom,hole.right-r,hole.bottom);
            marks.lineTo(hole.right-r-length,hole.bottom);
            marks.moveTo(hole.left+r+length,hole.bottom);marks.lineTo(hole.left+r,hole.bottom);
            marks.quadTo(hole.left,hole.bottom,hole.left,hole.bottom-r);
            marks.lineTo(hole.left,hole.bottom-r-length);
            canvas.drawPath(marks,corners);

            int left=Math.round(hole.left+dp(22));
            int width=Math.max(1,Math.round(hole.width()-dp(44)));
            if(beamLeft!=left||beamWidth!=width){
                beamLeft=left;
                beamWidth=width;
                beam.setShader(new LinearGradient(left,0,left+width,0,
                        new int[]{0x00F3E3C2,0xAAD5B06A,0x00F3E3C2},
                        null,Shader.TileMode.CLAMP));
            }
            float range=Math.max(1f,hole.height()-dp(52));
            float progress=(SystemClock.uptimeMillis()%2400L)/2400f;
            float y=dp(26)+hole.top+range*progress;
            canvas.drawRoundRect(new RectF(left,y-dp(7),left+width,y+dp(7)),
                    dp(7),dp(7),glow);
            canvas.drawRoundRect(new RectF(left,y-dp(1),left+width,y+dp(1)),
                    dp(1),dp(1),beam);
            if(animating&&isAttachedToWindow()&&getVisibility()==View.VISIBLE){
                postInvalidateOnAnimation();
            }
        }
    }
}
