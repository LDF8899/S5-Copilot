package cn.s5.voice;
import android.app.Activity;
import android.app.AlertDialog;
import android.text.InputType;
import android.os.Bundle;
import android.graphics.*;
import android.graphics.drawable.GradientDrawable;
import android.media.MediaPlayer;
import android.view.*;
import android.widget.*;
import android.content.*;
import java.io.*;
import java.util.Locale;

public final class Main extends Activity {
    static final int WHITE=0xfff7f8f8, MUTED=0xffa4abb7, BLUE=0xff9ca6ff;
    TextView status, hint, clipText, codeText;
    Button connect, play, save;
    Wave wave;
    File last;
    MediaPlayer player;
    boolean online;
    SharedPreferences prefs;
    TextView aiState,question,answer;
    Button settings,demo;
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
        connect=button(panel,"连接相机",0xff5e6ad2,v->{if(link!=null&&link.online)link.end("已断开");else startLink(false);});
        prefs=getSharedPreferences("assistant",MODE_PRIVATE);
        LinearLayout assistant=box(col);
        label(assistant,"DeepSeek   ·   摄影助手",15,BLUE,0);
        aiState=label(assistant,"",16,WHITE,8);
        question=label(assistant,"",15,MUTED,8);
        answer=label(assistant,"",17,WHITE,8);
        answer.setTextIsSelectable(true);
        settings=button(assistant,"设置 DeepSeek",0xff292b34,v->configure());
        demo=button(assistant,"免密钥测试连接",0xff22232a,v->startLink(true));
        resetAssistant();
        label(assistant,"问答需开启移动数据。在相机「AI 语音」中可打开「机身朗读回答」。",13,MUTED,10);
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
        label(col,"仅使用相机麦克风。配对后支持后台接收，连接期间耗电会增加。可在通知栏或应用内断开。新录音覆盖上一条，重要录音请先导出。",13,MUTED,18);
        setContentView(sc);updateClip();
    }
    boolean enabled(){return prefs.contains("key")&&prefs.getBoolean("enabled",false);}
    void show(TextView label,String value){
        if(value==null)return;
        label.setText(value);label.setVisibility(value.isEmpty()?View.GONE:View.VISIBLE);
    }
    void resetAssistant(){
        aiState.setText(enabled()?"已开启   ·   "+(prefs.getBoolean("remote",false)?"云端朗读":"系统离线朗读"):"仅接收录音   ·   问答已关闭");
        show(question,"");show(answer,"");
    }
    void configure(){
        if(online){toast("请先断开相机连接");return;}
        LinearLayout p=new LinearLayout(this);p.setOrientation(LinearLayout.VERTICAL);
        p.setPadding(px(22),px(8),px(22),px(4));
        label(p,"开启后，新录音会通过移动数据发给 DeepSeek 转写并回答，天气等问题可能触发联网搜索。服务按量计费。密钥加密保存在本机。",14,MUTED,4);
        boolean saved=prefs.contains("key");
        EditText key=new EditText(this);
        key.setInputType(InputType.TYPE_CLASS_TEXT|InputType.TYPE_TEXT_VARIATION_PASSWORD);
        key.setHint(saved?"已保存，留空沿用原密钥":"DeepSeek API Key");key.setSingleLine();
        key.setSaveEnabled(false);
        if(android.os.Build.VERSION.SDK_INT>=26)key.setImportantForAutofill(View.IMPORTANT_FOR_AUTOFILL_NO_EXCLUDE_DESCENDANTS);
        add(p,key,56,10);
        CheckBox use=new CheckBox(this);use.setText("开启语音问答");use.setChecked(!saved||enabled());add(p,use,-2,8);
        CheckBox remote=new CheckBox(this);remote.setText("用 DeepSeek 云端朗读（另计费）");
        remote.setChecked(prefs.getBoolean("remote",false));add(p,remote,-2,4);
        label(p,"默认使用系统离线中文语音。仅当相机请求朗读时合成，声音由机身播放。",13,MUTED,4);
        ScrollView sc=new ScrollView(this);sc.addView(p);
        AlertDialog.Builder builder=new AlertDialog.Builder(this).setTitle("设置 DeepSeek").setView(sc)
            .setPositiveButton("保存",null).setNegativeButton("取消",null);
        if(saved)builder.setNeutralButton("清除密钥",(d,w)->{
            try{Vault.clear(prefs);}catch(Exception e){toast("清除异常，请检查设置");}
            resetAssistant();
        });
        AlertDialog dialog=builder.create();
        dialog.getWindow().addFlags(WindowManager.LayoutParams.FLAG_SECURE);
        dialog.setOnDismissListener(d->key.setText(""));
        dialog.show();
        dialog.getButton(AlertDialog.BUTTON_POSITIVE).setOnClickListener(v->{
            String k=key.getText().toString().trim();
            if(k.isEmpty()&&use.isChecked()&&!saved){key.setError("请填写密钥");return;}
            if(!k.isEmpty()&&!k.matches("[!-~]{12,512}")){key.setError("请检查密钥格式");return;}
            try{
                if(!k.isEmpty())Vault.save(prefs,k);
                if(use.isChecked()&&!Vault.load(prefs).matches("[!-~]{12,512}"))throw new IOException();
                if(!prefs.edit().putBoolean("enabled",use.isChecked()).putBoolean("remote",remote.isChecked()).commit())throw new IOException();
                resetAssistant();dialog.dismiss();
            }catch(Exception e){toast("密钥保存或读取失败，请重新填写");}
        });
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
    LinkService link;
    boolean bound;
    int lastClip=-1;
    final ServiceConnection binding=new ServiceConnection(){
        public void onServiceConnected(ComponentName name,android.os.IBinder service){
            link=((LinkService.Local)service).owner();
            link.observer=Main.this::renderLink;lastClip=-1;renderLink();
        }
        public void onServiceDisconnected(ComponentName name){
            link=null;online=false;status.setText("连接服务已停止");controls(false);
        }
    };
    void controls(boolean ready){
        connect.setEnabled(ready);demo.setEnabled(ready);settings.setEnabled(ready);
    }
    void renderLink(){
        LinkService l=link;if(l==null)return;
        controls(true);
        online=l.online;
        status.setText(l.status);show(codeText,l.pin);
        connect.setText(online?"断开连接":"连接相机");
        demo.setVisibility(online?View.GONE:View.VISIBLE);
        settings.setText(online?"断开连接后可设置":"设置 DeepSeek");
        hint.setText(!online?"先连接 LUMIX Lab 独立热点，在相机「AI 语音」中开启连接。":
            !l.pin.isEmpty()?"两端一致时，在相机上选「配对码一致，允许连接」。":
            "长按 LVF 说话，松开发送，最长 12 秒。可切到后台，结束后请断开。");
        if(l.assistant.isEmpty())resetAssistant();else aiState.setText(l.assistant);
        show(question,l.question);show(answer,l.answer);
        if(lastClip!=l.clips){lastClip=l.clips;updateClip();}
    }
    void startLink(boolean test){
        if(link==null||link.online)return;
        controls(false);
        Intent i=new Intent(this,LinkService.class).putExtra("test",test);
        try{
            if(android.os.Build.VERSION.SDK_INT>=26)startForegroundService(i);else startService(i);
        }catch(RuntimeException e){controls(true);toast("无法启动连接服务");}
    }
    protected void onStart(){
        super.onStart();controls(false);
        bound=bindService(new Intent(this,LinkService.class),binding,BIND_AUTO_CREATE);
        if(!bound)status.setText("服务不可用，请重新打开应用");
    }
    protected void onStop(){
        if(link!=null){link.observer=null;link=null;}
        if(bound){unbindService(binding);bound=false;}
        stopAudio();super.onStop();
    }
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
