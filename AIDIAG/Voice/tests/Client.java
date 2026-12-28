package cn.s5.voice;
import java.net.*;
import java.io.*;
import java.nio.file.*;
import java.util.Arrays;

public class Client {
    static int clips,samples,periodic;
    public static void main(String[] args) throws Exception {
        File d=new File(args[1]);
        boolean field=args.length==3&&args[2].equals("field");
        boolean auto=args.length==3&&args[2].equals("auto");
        boolean meter=auto||(args.length==3&&args[2].equals("manual"));
        try(Socket s=new Socket("127.0.0.1",Integer.parseInt(args[0]))){
            try {
                Receiver.receive(s,d,"123456",new Receiver.Events(){
                    public void event(String s,int n){System.out.println(s+" "+n);}
                    public void meter(String json,boolean automatic){
                        int seq=automatic?++periodic:++samples;
                        if(!meter||(automatic&&!auto)||!json.contains("\"seq\":"+seq)||!json.contains("\"probe\":"))throw new AssertionError();
                        System.out.println("PASS "+(automatic?"auto":"manual")+" meter "+seq);
                    }
                    public void sample(String json){
                        if(!field||++samples!=1||clips!=0||!json.contains("\"seq\":1")||
                            !json.matches(".*\"probe\":\"[0-9a-f]{92}\".*")||json.length()>=1528)throw new AssertionError();
                        System.out.println("PASS labeled field data "+json.length()+" bytes");
                    }
                    public void saved(File file,int id,int n){
                        try{
                            byte[] b=Files.readAllBytes(file.toPath());
                            int wanted=(++clips==1?1500:2248)*512;
                            if(clips>2||id!=clips||n!=wanted||b.length!=44+n||
                                !Arrays.equals(Arrays.copyOf(b,44),Receiver.wav(n)))throw new AssertionError();
                            for(int i=0;i<n/2;i++){
                                int sample=(short)((b[44+2*i]&255)|(b[45+2*i]<<8));
                                if(sample!=i%30000-15000)throw new AssertionError("sample "+i);
                            }
                            System.out.println("PASS clip "+id+" ("+n+" bytes)");
                        }catch(Exception ex){throw new RuntimeException(ex);}
                    }
                },args.length==3?new Receiver.Assistant(){
                    public byte[] speech(String text) {
                        byte[] data=new byte[345600];
                        for(int k=0;k<data.length;k+=2){data[k]=100;data[k+1]=3;}
                        byte[] out=SpeechAudio.convert(data,24000,1,0,data.length);
                        if(out.length!=691200)throw new AssertionError();
                        return out;
                    }
                    public Receiver.Reply ask(File file,String context){
                        if(!context.contains("\"av\":946")||!context.contains("\"tv\":1769")||
                           !context.contains("\"sv\":768")||!context.contains("\"ib\":256")||
                           !context.contains("\"fps\":60")||!context.contains("\"st\":0")||
                           !context.contains("\"prog\":16")||!context.contains("\"mm\":2")||
                           !context.contains("\"fm\":4")||!context.contains("\"af\":2")||
                           !context.contains("\"afx\":102")||!context.contains("\"afy\":102")||
                           !context.contains("\"afw\":51")||!context.contains("\"afh\":64")||
                           !context.contains("\"afst\":130")||
                           !context.contains("\"focal\":35")||!context.contains("\"isox\":400")||
                           !context.contains("\"aedev\":64")||
                           !context.contains("\"lensn\":\"LUMIX S 20-60/F3.5-5.6\"")||
                           context.length()<800)
                            throw new AssertionError("missing camera context: "+context);
                        System.out.println("PASS camera context received ("+context.length()+" bytes)");
                        if(clips==2)return new Receiver.Reply(true,"网络暂不可用");
                        StringBuilder b=new StringBuilder("建议\n  快门 1/250 秒。");
                        for(int i=0;i<100;i++)b.append('光');
                        return new Receiver.Reply(false,b.toString());
                    }
                    public void delivered(Receiver.Reply answer){
                        System.out.println("PASS returned "+(answer.error?"error":"answer")+" acknowledged by camera code");
                    }
                }:null,field,meter,auto);
            }catch(EOFException expected){}
        }
        if(periodic!=(auto?2:0)||samples!=(field||meter?1:0)||clips!=2 || new File(d,"last.wav").length()!=2248*512+44 ||
           d.listFiles((dir,name)->name.endsWith(".part")).length!=0)throw new AssertionError();
        System.out.println("PASS incomplete third frame kept second file intact");
    }
}
