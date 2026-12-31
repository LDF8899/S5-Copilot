package cn.s5.voice;

/** Pure Java timing tests. No phone, image contents or network required. */
public final class PhotoSlotTest {
    private static void check(boolean value){if(!value)throw new AssertionError();}
    public static void main(String[] args){
        PhotoSlot<Object> slot=new PhotoSlot<>();
        Object a=new Object(),b=new Object();
        slot.replace(a);
        check(!slot.approve(b,0)&&slot.approve(a,100));
        check(slot.remaining(100)==60&&slot.remaining(1099)==60&&slot.remaining(1100)==59);
        check(slot.remaining(60099)==1&&slot.reserve(60100)==null);
        check(slot.approve(a,70000)&&slot.revoke(a)&&!slot.busy()&&slot.peek()==a);
        check(slot.reserve(70001)==null);
        // Approval after the first voice header belongs to the following clip.
        check(slot.approve(a,70002)&&!slot.finish(null)&&slot.remaining(70003)==60);
        Object first=slot.reserve(70004);
        check(first==a&&slot.busy()&&!slot.approve(a,70005)&&slot.reserve(70006)==null);
        check(!slot.revoke(a)&&slot.valid(a));
        slot.replace(b);
        check(!slot.valid(first)&&slot.approve(b,70007)&&!slot.finish(first));
        check(slot.peek()==b&&slot.reserve(70008)==b&&slot.finish(b)&&!slot.finish(b));
        check(!slot.busy()&&slot.peek()==null);
        slot.replace(a);check(slot.approve(a,90000)&&slot.reserve(90001)==a);
        slot.replace(null);check(!slot.finish(a)&&slot.peek()==null);
        System.out.println("PASS one-shot, countdown, cancel, late approval, replacement and disconnect");
    }
}
