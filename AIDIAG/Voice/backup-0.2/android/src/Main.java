package cn.s5.voice;
import android.app.Activity;
import android.app.AlertDialog;
import android.speech.tts.*;
import android.text.InputType;
import java.util.concurrent.*;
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
    SharedPreferences prefs;
    DeepSeek ai;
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
        connect=button(panel,"连接相机",0xff5e6ad2,v->{if(online)end("已断开");else startLink(false);});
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
        label(col,"仅使用相机麦克风。前台接收，离开应用断开连接。新录音覆盖上一条，重要录音请先导出。",13,MUTED,18);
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
    void update(int gen,String state,String q,String a){
        runOnUiThread(()->{if(gen==generation){aiState.setText(state);show(question,q);show(answer,a);}});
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
    byte[] offlineSpeech(int gen,String text)throws Exception{
        if(gen!=generation)throw new InterruptedIOException();
        String engine=null;
        for(android.content.pm.ResolveInfo r:getPackageManager().queryIntentServices(new Intent(TextToSpeech.Engine.INTENT_ACTION_TTS_SERVICE),0)){
            if((r.serviceInfo.applicationInfo.flags&android.content.pm.ApplicationInfo.FLAG_SYSTEM)==0)continue;
            engine=r.serviceInfo.packageName;
            if("com.oplus.ttsaccessibilityengine".equals(engine))break;
        }
        if(engine==null)throw new IOException();
        ArrayBlockingQueue<Integer> init=new ArrayBlockingQueue<>(1),done=new ArrayBlockingQueue<>(1);
        TextToSpeech tts=new TextToSpeech(this,s->init.offer(s),engine);
        File f=null;
        try{
            if(!Integer.valueOf(TextToSpeech.SUCCESS).equals(init.poll(6,TimeUnit.SECONDS)))throw new IOException();
            Voice selected=null;
            for(Voice v:tts.getVoices()){
                if(!"zh".equals(v.getLocale().getLanguage())||v.isNetworkConnectionRequired()||
                    v.getFeatures().contains(TextToSpeech.Engine.KEY_FEATURE_NOT_INSTALLED))continue;
                selected=v;if("CN".equals(v.getLocale().getCountry()))break;
            }
            if(selected==null||tts.setVoice(selected)!=TextToSpeech.SUCCESS||gen!=generation)throw new IOException();
            tts.setOnUtteranceProgressListener(new UtteranceProgressListener(){
                public void onStart(String id){}
                public void onDone(String id){done.offer(1);}
                public void onError(String id){done.offer(0);}
            });
            f=File.createTempFile("speech-",".wav",getCacheDir());
            if(tts.synthesizeToFile(text,new Bundle(),f,"s5")!=TextToSpeech.SUCCESS||
                    !Integer.valueOf(1).equals(done.poll(14,TimeUnit.SECONDS))||gen!=generation)throw new IOException();
            try(InputStream in=new FileInputStream(f)){return SpeechAudio.wave(DeepSeek.read(in,8388608));}
        }finally{tts.shutdown();if(f!=null)f.delete();}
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
    Receiver.Assistant localDemo(int gen){
        return new Receiver.Assistant(){
            public Receiver.Reply ask(File f){
                String s="本地测试，语音已收到。";
                update(gen,"仅本地测试","",s);
                return new Receiver.Reply(false,s);
            }
            public void delivered(Receiver.Reply r){
                update(gen,"测试文字已传回，请检查机身朗读开关",null,null);
            }
            public byte[] speech(String text)throws IOException{
                update(gen,"正在测试系统离线朗读…",null,null);
                try{
                    byte[] pcm=offlineSpeech(gen,text);
                    if(pcm.length<128)throw new IOException();
                    update(gen,"离线合成成功，正在回传",null,null);
                    return pcm;
                }catch(Exception ex){
                    if(gen!=generation)throw new InterruptedIOException();
                    update(gen,"离线合成不可用，改为回传本次录音前 2 秒",null,null);
                    try(InputStream in=new FileInputStream(last)){
                        byte[] wav=DeepSeek.read(in,1152044);
                        return SpeechAudio.convert(wav,48000,1,44,Math.min(192000,wav.length-44));
                    }
                }
            }
        };
    }
    synchronized void end(String reason){
        ++generation;online=false;Socket s=socket;socket=null;
        if(ai!=null){ai.stop();ai=null;}
        aiState.setText(enabled()?"已断开   ·   问答已开启":"已断开   ·   问答已关闭");
        demo.setVisibility(View.VISIBLE);
        settings.setText("设置 DeepSeek");
        if(s!=null)try{s.close();}catch(IOException ignored){}
        getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        status.setText(reason);codeText.setVisibility(View.GONE);connect.setText("连接相机");
        hint.setText("检查独立热点和相机「AI 语音」开关。请让应用保持在前台。");
        updateClip();
    }
    void startLink(boolean test){
        if(online)return;
        final int g=++generation;online=true;
        resetAssistant();
        ai=!test&&enabled()?new DeepSeek(this,g,prefs):null;
        final Receiver.Assistant session=test?localDemo(g):ai;
        if(test)aiState.setText("仅本地测试，开启机身朗读后回传测试语音。离线合成不可用时回放刚录的前 2 秒。");
        demo.setVisibility(View.GONE);settings.setText("断开连接后可设置");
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
                },session);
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
