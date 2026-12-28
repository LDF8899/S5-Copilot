package cn.s5.voice;
import android.app.Activity;
import android.os.Bundle;
import android.graphics.*;
import android.graphics.drawable.GradientDrawable;
import android.net.*;
import android.media.MediaPlayer;
import android.view.*;
import android.widget.*;
import android.content.*;
import java.io.*;
import java.net.*;
import java.security.SecureRandom;
import java.util.Locale;

public final class Main extends Activity {
    static final int WHITE=0xfff7f8f8, MUTED=0xffa4abb7, BLUE=0xff9ca6ff;
    TextView status, hint, clipText, codeText;
    Button connect, play, save;
    Wave wave;
    File last;
    MediaPlayer player;
    volatile Socket socket;
    volatile int generation;
    boolean online;
    int px(int n) {return (int)(n*getResources().getDisplayMetrics().density+0.5f);}
    GradientDrawable bg(int c,int radius) {
        GradientDrawable g=new GradientDrawable();g.setColor(c);g.setCornerRadius(px(radius));return g;
    }
    LinearLayout box(LinearLayout parent) {
        LinearLayout l=new LinearLayout(this);l.setOrientation(LinearLayout.VERTICAL);
        l.setPadding(px(18),px(17),px(18),px(18));
        GradientDrawable g=bg(0xff111215,20);g.setStroke(px(1),0xff27292f);l.setBackground(g);
        add(parent,l,-2,16);return l;
    }
    void add(LinearLayout root,View v,int height,int top) {
        LinearLayout.LayoutParams lp=new LinearLayout.LayoutParams(-1,height<0?height:px(height));
        lp.topMargin=px(top);root.addView(v,lp);
    }
    TextView label(LinearLayout p,String s,int size,int color,int top) {
        TextView v=new TextView(this);v.setTextColor(color);v.setTextSize(size);v.setText(s);
        v.setLineSpacing(px(2),1);add(p,v,-2,top);return v;
    }
    Button button(LinearLayout p,String s,int c,View.OnClickListener ev) {
        Button b=new Button(this);b.setText(s);b.setTextColor(WHITE);b.setBackground(bg(c,13));
        b.setOnClickListener(ev);b.setTextSize(16);b.setAllCaps(false);add(p,b,50,12);return b;
    }
    protected void onCreate(Bundle b) {
        super.onCreate(b);last=new File(getFilesDir(),"last.wav");
        getWindow().setStatusBarColor(0xff060709);getWindow().setNavigationBarColor(0xff060709);
        ScrollView sc=new ScrollView(this); sc.setBackgroundColor(0xff060709);
        LinearLayout col=new LinearLayout(this);col.setOrientation(LinearLayout.VERTICAL);
        col.setPadding(px(21),px(24),px(21),px(28));sc.addView(col);
        label(col,"DC-S5    /    VOICE",13,BLUE,0).setLetterSpacing(.15f);
        label(col,"机身语音",30,WHITE,7).setTypeface(Typeface.DEFAULT_BOLD);
        LinearLayout panel=box(col);
        label(panel,"相机连接   ·   192.168.54.1",13,MUTED,0);
        status=label(panel,"等待连接",21,WHITE,7);
        codeText=label(panel,"",28,BLUE,6);codeText.setLetterSpacing(.16f);codeText.setVisibility(View.GONE);
        hint=label(panel,"先连接 LUMIX Lab 独立热点，在相机「AI 语音」中开启连接。",15,MUTED,8);
        connect=button(panel,"连接相机",0xff5e6ad2,v->{if(online)end("已断开");else startLink();});
        LinearLayout clip=box(col);
        label(clip,"最近一条录音",15,WHITE,0);
        wave=new Wave(this);add(clip,wave,66,10);
        clipText=label(clip,"还没有收到录音",14,MUTED,5);
        play=button(clip,"播放录音",0xff292b34,v->listen());
        save=button(clip,"导出 WAV",0xff22232a,v->{
            Intent i=new Intent(Intent.ACTION_CREATE_DOCUMENT).setType("audio/wav")
                .addCategory(Intent.CATEGORY_OPENABLE).putExtra(Intent.EXTRA_TITLE,"S5-voice.wav");
            try {startActivityForResult(i,7);}catch(Exception e){toast("无法打开文件选择器");}
        });
        label(col,"仅使用相机麦克风。前台接收，离开应用断开连接。新录音覆盖上一条，重要录音请先导出。",13,MUTED,18);
        setContentView(sc);updateClip();
    }
    void updateClip() {
        stopAudio();
        boolean ok=last.length()>44;
        play.setEnabled(ok);save.setEnabled(ok);play.setAlpha(ok?1f:.45f);save.setAlpha(ok?1f:.45f);
        if(ok)clipText.setText(String.format(Locale.US,"%.2f 秒   ·   48 kHz   ·   单声道",(last.length()-44)/96000.0));
        wave.load();
    }
    void toast(String s){Toast.makeText(this,s,Toast.LENGTH_SHORT).show();}
    void stopAudio(){
        if(player!=null){player.release();player=null;play.setText("播放录音");}
    }
    void listen(){
        if(player!=null){stopAudio();return;}
        try{
            player=new MediaPlayer();player.setDataSource(last.getAbsolutePath());
            player.setOnCompletionListener(m->stopAudio());player.prepare();player.start();
            play.setText("停止播放");
        }catch(Exception e){stopAudio();toast("播放失败");}
    }
    Network wifi() throws IOException {
        ConnectivityManager cm=(ConnectivityManager)getSystemService(CONNECTIVITY_SERVICE);
        for(Network n:cm.getAllNetworks()){
            NetworkCapabilities c=cm.getNetworkCapabilities(n);
            if(c==null||!c.hasTransport(NetworkCapabilities.TRANSPORT_WIFI))continue;
            LinkProperties l=cm.getLinkProperties(n);if(l==null)continue;
            for(LinkAddress a:l.getLinkAddresses())
                if(a.getAddress().getHostAddress().startsWith("192.168.54."))return n;
        }
        throw new IOException("请连接相机独立热点，保留无互联网连接");
    }
    void end(String reason){
        ++generation;online=false;Socket s=socket;socket=null;
        if(s!=null)try{s.close();}catch(IOException ignored){}
        getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        status.setText(reason);codeText.setVisibility(View.GONE);connect.setText("连接相机");
        hint.setText("检查独立热点和相机「AI 语音」开关。请让应用保持在前台。");
        updateClip();
    }
    void startLink(){
        final int g=++generation;online=true;
        final String pin=String.format(Locale.US,"%06d",new SecureRandom().nextInt(1000000));
        status.setText("正在连接…");connect.setText("断开连接");hint.setText("正在查找相机热点");
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        new Thread(()->{
            try(Socket s=new Socket()){
                Network w=wifi();
                synchronized(this){if(g!=generation)return;socket=s;}
                w.bindSocket(s);
                s.connect(new InetSocketAddress("192.168.54.1",53515),5000);
                if(g!=generation)return;
                Receiver.receive(s,getFilesDir(),pin,new Receiver.Events(){
                    public void event(String name,int size){runOnUiThread(()->{
                        if(g!=generation)return;
                        if(name.equals("check")){
                            status.setText("核对配对码");codeText.setText(pin);codeText.setVisibility(View.VISIBLE);
                            hint.setText("两端一致时，在相机上选「配对码一致，允许连接」。");
                        }else{
                            codeText.setVisibility(View.GONE);
                            status.setText(name.equals("ready")?"已连接":"正在接收…");
                            hint.setText("退出相机菜单，长按 LVF。看到「正在聆听」后说话，松开发送，最长 12 秒。");
                        }
                    });}
                    public void saved(File f,int id,int bytes){runOnUiThread(()->{
                        if(g!=generation)return;
                        status.setText("已收到录音");updateClip();
                    });}
                });
            }catch(Exception e){
                String msg=e instanceof SocketTimeoutException?"连接超时":e instanceof EOFException?"相机已断开":
                    e.getMessage()!=null&&e.getMessage().startsWith("请连接")?"请先连接相机热点":"连接中断或不可用";
                runOnUiThread(()->{if(g==generation)end(msg);});
            }
        },"S5Receiver").start();
    }
    protected void onStop(){if(online)end("已断开");stopAudio();super.onStop();}
    protected void onActivityResult(int r,int result,Intent data){
        super.onActivityResult(r,result,data);
        if(r!=7||result!=RESULT_OK||data==null||data.getData()==null)return;
        new Thread(()->{
            try(InputStream in=new FileInputStream(last); OutputStream out=getContentResolver().openOutputStream(data.getData())){
                byte[] b=new byte[16384];int n;while((n=in.read(b))!=-1)out.write(b,0,n);
            }catch(Exception e){runOnUiThread(()->toast("导出失败"));return;}
            runOnUiThread(()->toast("已导出"));
        }).start();
    }
    final class Wave extends View {
        Paint p=new Paint(Paint.ANTI_ALIAS_FLAG);
        float[] peaks=new float[76];
        Wave(Context c){super(c);}
        void load(){
            java.util.Arrays.fill(peaks,0);
            if(last.length()>44 && last.length()<=1152044)try(DataInputStream f=new DataInputStream(new BufferedInputStream(new FileInputStream(last)))){
                int ns=(int)((last.length()-44)/2);f.skipBytes(44);
                for(int i=0;i<ns;i++){
                    float a=Math.abs((int)Short.reverseBytes(f.readShort()))/32768f;
                    int k=i*peaks.length/ns;peaks[k]=Math.max(peaks[k],a);
                }
            }catch(IOException ignored){}
            invalidate();
        }
        protected void onDraw(Canvas c){
            float step=getWidth()/(float)peaks.length,mid=getHeight()*.5f;
            p.setStrokeWidth(step*.58f);p.setStrokeCap(Paint.Cap.ROUND);
            for(int i=0;i<peaks.length;i++){
                p.setColor(peaks[i]>0?BLUE:0xff464858);float h=1+mid*.88f*(float)Math.sqrt(peaks[i]);
                c.drawLine((i+.5f)*step,mid-h,(i+.5f)*step,mid+h,p);
            }
        }
    }
}
