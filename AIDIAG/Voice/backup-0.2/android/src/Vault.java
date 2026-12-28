package cn.s5.voice;

import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;
import android.content.SharedPreferences;
import android.util.Base64;
import java.nio.charset.StandardCharsets;
import java.security.KeyStore;
import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import javax.crypto.spec.GCMParameterSpec;

final class Vault {
    private static final String NAME="s5voice_deepseek_1";
    static KeyStore store() throws Exception {
        KeyStore ks=KeyStore.getInstance("AndroidKeyStore");ks.load(null);return ks;
    }
    static void clear(SharedPreferences p) throws Exception {
        if(!p.edit().clear().commit())throw new java.io.IOException();
        store().deleteEntry(NAME);
    }
    static void save(SharedPreferences p,String key) throws Exception {
        KeyStore ks=store();
        if(!ks.containsAlias(NAME)){
            KeyGenerator g=KeyGenerator.getInstance("AES","AndroidKeyStore");
            g.init(new KeyGenParameterSpec.Builder(NAME,KeyProperties.PURPOSE_ENCRYPT|KeyProperties.PURPOSE_DECRYPT)
                    .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
                    .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE).setKeySize(256).build());
            g.generateKey();
        }
        Cipher c=Cipher.getInstance("AES/GCM/NoPadding");
        c.init(Cipher.ENCRYPT_MODE,(SecretKey)ks.getKey(NAME,null));
        byte[] data=c.doFinal(key.getBytes(StandardCharsets.UTF_8));
        if(!p.edit().putString("iv",Base64.encodeToString(c.getIV(),Base64.NO_WRAP))
                .putString("key",Base64.encodeToString(data,Base64.NO_WRAP)).commit())throw new java.io.IOException();
    }
    static String load(SharedPreferences p) throws Exception {
        Cipher c=Cipher.getInstance("AES/GCM/NoPadding");
        c.init(Cipher.DECRYPT_MODE,store().getKey(NAME,null),
                new GCMParameterSpec(128,Base64.decode(p.getString("iv",""),Base64.NO_WRAP)));
        return new String(c.doFinal(Base64.decode(p.getString("key",""),Base64.NO_WRAP)),StandardCharsets.UTF_8);
    }
}
