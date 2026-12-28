package cn.s5.voice;

import org.json.JSONObject;
import java.util.Arrays;
import java.util.Locale;

/** Landscape DC-S5. 16 bits is the transport width, not a white point.
 * Use a low percentile as background and keep the unscaled peak for inspection. */
final class Meter {
    final int[] cells=new int[144];
    final int[] regions=new int[9];
    final String[] places={"左上","上方","右上","左侧","中央","右侧","左下","下方","右下"};
    final String[] values={"—","—","—","—"};
    final long when=System.currentTimeMillis();
    String mode="",style="",focus="",source,lens="",ev="",area="暂无读数",advice="短按 LVF 获取画面亮度。";
    int peak,floor,dominance,brightest;
    boolean valid;
    Meter(JSONObject o,String origin){
        source=origin;
        int p=o.optInt("prog",-1),fm=o.optInt("fm",-1),iso=o.optInt("isox",0);
        mode=(o.optInt("vid",0)&4)!=0?"视频":p==11?"P":p==16?"A":p==17?"S":p==18?"M":"";
        focus=fm==4?"AF-S":fm==5?"AF-C":fm==3?"MF":"";
        int st=o.optInt("st",-1);
        style=st==0?"标准":st==3?"黑白":st==10?"V-Log":st>=0?DeepSeek.styleName(st):"";
        lens=o.optString("lensn","");
        if(o.has("ev"))ev=DeepSeek.signedEv(o.optInt("ev"));
        if(o.has("av")&&o.optInt("av")>0)values[0]=DeepSeek.apertureText(o.optInt("av"));
        if(o.optLong("tvx",0)!=0)values[1]=DeepSeek.shutterCodeText(o.optLong("tvx"));
        else if(o.has("tv"))values[1]="≈"+DeepSeek.shutterText(o.optInt("tv"));
        if(iso>0)values[2]=Integer.toString(iso);
        if(o.optInt("focal",0)>0)values[3]=o.optInt("focal")+" mm";
        String z=o.optString("z","");
        if(!z.matches("[0-9a-fA-F]{576}"))return;
        valid=true;
        for(int i=0;i<144;i++)cells[i]=Integer.parseInt(z.substring(4*i,4*i+4),16);
        int[] sorted=cells.clone();Arrays.sort(sorted);floor=sorted[14];peak=sorted[143];
        if(peak==0){area="全黑";advice="144 区均为零，请检查镜头盖或增加环境光。";return;}
        if(peak-floor<=Math.max(4,peak/10)){
            area="明暗接近";advice="各区读数接近。先确定主体，再用相机直方图检查曝光。";return;
        }
        int sum=0;
        for(int i=0;i<144;i++){
            int v=Math.max(0,cells[i]-floor);sum+=v;
            int r=i/48*3+(i%12)/4;
            regions[r]+=v;
        }
        for(int i=1;i<9;i++)if(regions[i]>regions[brightest])brightest=i;
        dominance=Math.round(regions[brightest]*100f/sum);
        if(dominance>=24){
            area=places[brightest]+"较亮";
            advice=area+"。若这里是主体，优先检查高光警告；若主体在暗处，试试补光或换角度。";
        }else{
            area="亮度分散";advice="亮度分布较分散。对主体测光，用高光警告检查最亮处。";
        }
    }
    String info(){
        StringBuilder b=new StringBuilder();
        for(String s:new String[]{mode,focus,style,ev})if(!s.isEmpty()){
            if(b.length()>0)b.append("   ·   ");b.append(s);
        }
        return b.toString();
    }
    String summary(){
        if(!valid)return "缺少测光数据";
        if(dominance==0)return area;
        StringBuilder s=new StringBuilder(area+"，九宫格相对亮度（横拍，从左到右、从上到下，各格占比%）");
        int sum=0;for(int v:regions)sum+=v;
        for(int i=0;i<9;i++)s.append(i%3==0?" / ":" ").append(Math.round(regions[i]*100f/sum));
        return s.toString();
    }
    String compact(){
        return (mode.isEmpty()?"":mode+" ")+values[0]+"  "+values[1]+"  ISO "+values[2]+"  "+values[3];
    }
    String context(){
        return "机身读数："+compact()+"，"+info()+"。\n横拍分区："+summary()+"。";
    }
}
