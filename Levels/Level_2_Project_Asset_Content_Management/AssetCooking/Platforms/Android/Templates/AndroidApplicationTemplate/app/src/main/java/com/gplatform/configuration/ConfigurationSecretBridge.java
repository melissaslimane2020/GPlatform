package com.gplatform.configuration;

import android.content.Context;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;

import java.security.GeneralSecurityException;
import java.security.KeyStore;
import java.util.Arrays;

import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import javax.crypto.spec.GCMParameterSpec;

/**
 * Android Keystore bridge used by GPlatform Configuration's native protector.
 *
 * Package this source in the consuming Android application's Java/Kotlin source
 * set and initialize the native bridge with the application Context before
 * loading or saving a snapshot containing secrets.
 */
public final class ConfigurationSecretBridge {
    private static final String KEYSTORE = "AndroidKeyStore";
    private static final String KEY_ALIAS_V1 = "gplatform.configuration.secret.v1";
    private static final String KEY_ALIAS_V2 = "gplatform.configuration.secret.v2";
    private static final String TRANSFORMATION = "AES/GCM/NoPadding";
    private static final int GCM_TAG_BITS = 128;
    private static final int IV_BYTES = 12;

    private ConfigurationSecretBridge() {}

    private static SecretKey getOrCreateKey(String alias) throws GeneralSecurityException {
        try {
            KeyStore keyStore = KeyStore.getInstance(KEYSTORE);
            keyStore.load(null);
            java.security.Key existing = keyStore.getKey(alias, null);
            if (existing instanceof SecretKey) return (SecretKey) existing;

            KeyGenerator generator = KeyGenerator.getInstance(
                    KeyProperties.KEY_ALGORITHM_AES, KEYSTORE);
            KeyGenParameterSpec specification = new KeyGenParameterSpec.Builder(
                    alias,
                    KeyProperties.PURPOSE_ENCRYPT | KeyProperties.PURPOSE_DECRYPT)
                    .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
                    .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
                    .setRandomizedEncryptionRequired(true)
                    .setKeySize(256)
                    .build();
            generator.init(specification);
            return generator.generateKey();
        } catch (java.io.IOException | java.security.cert.CertificateException exception) {
            throw new GeneralSecurityException("Android Keystore initialization failed", exception);
        }
    }

    private static SecretKey getExistingKey(String alias) throws GeneralSecurityException {
        try {
            KeyStore keyStore = KeyStore.getInstance(KEYSTORE);
            keyStore.load(null);
            java.security.Key existing = keyStore.getKey(alias, null);
            if (!(existing instanceof SecretKey))
                throw new GeneralSecurityException("Required historical Android Keystore key is unavailable");
            return (SecretKey) existing;
        } catch (java.io.IOException | java.security.cert.CertificateException exception) {
            throw new GeneralSecurityException("Android Keystore lookup failed", exception);
        }
    }

    public static byte[] protect(Context context, byte[] plaintext)
            throws GeneralSecurityException {
        return protectWithAlias(context, plaintext, KEY_ALIAS_V2);
    }

    // Package-private, isolated aliases let instrumentation exercise the same
    // Keystore implementation without deleting or replacing application keys.
    static byte[] protectForInstrumentationTest(Context context, byte[] plaintext, String alias)
            throws GeneralSecurityException {
        if (!isInstrumentationAlias(alias))
            throw new GeneralSecurityException("Unsupported instrumentation key alias");
        return protectWithAlias(context, plaintext, alias);
    }

    private static byte[] protectWithAlias(Context context, byte[] plaintext, String alias)
            throws GeneralSecurityException {
        if (context == null || plaintext == null || plaintext.length == 0)
            throw new GeneralSecurityException("Invalid secret input");
        byte[] iv = null;
        byte[] encrypted = null;
        try {
            Cipher cipher = Cipher.getInstance(TRANSFORMATION);
            cipher.init(Cipher.ENCRYPT_MODE, getOrCreateKey(alias));
            iv = cipher.getIV();
            if (iv == null || iv.length != IV_BYTES)
                throw new GeneralSecurityException("Unexpected Android Keystore GCM IV length");
            encrypted = cipher.doFinal(plaintext);
            byte[] result = new byte[iv.length + encrypted.length];
            System.arraycopy(iv, 0, result, 0, iv.length);
            System.arraycopy(encrypted, 0, result, iv.length, encrypted.length);
            return result;
        } finally {
            // Wipe even when Keystore lookup, cipher initialization, or encryption fails.
            Arrays.fill(plaintext, (byte) 0);
            if (encrypted != null) Arrays.fill(encrypted, (byte) 0);
            if (iv != null) Arrays.fill(iv, (byte) 0);
        }
    }

    public static byte[] unprotect(Context context, byte[] protectedBytes, String keyAlias)
            throws GeneralSecurityException {
        if (!KEY_ALIAS_V1.equals(keyAlias) && !KEY_ALIAS_V2.equals(keyAlias))
            throw new GeneralSecurityException("Unsupported Android Keystore key version");
        return unprotectWithAlias(context, protectedBytes, keyAlias);
    }

    static byte[] unprotectForInstrumentationTest(
            Context context, byte[] protectedBytes, String keyAlias) throws GeneralSecurityException {
        if (!isInstrumentationAlias(keyAlias))
            throw new GeneralSecurityException("Unsupported instrumentation key alias");
        return unprotectWithAlias(context, protectedBytes, keyAlias);
    }

    private static boolean isInstrumentationAlias(String alias) {
        return "gplatform.configuration.instrumentation.secret.v1".equals(alias) ||
                "gplatform.configuration.instrumentation.secret.v2".equals(alias);
    }

    private static byte[] unprotectWithAlias(Context context, byte[] protectedBytes, String keyAlias)
            throws GeneralSecurityException {
        if (context == null || protectedBytes == null ||
                protectedBytes.length <= IV_BYTES + (GCM_TAG_BITS / 8))
            throw new GeneralSecurityException("Invalid protected secret input");
        byte[] iv = Arrays.copyOfRange(protectedBytes, 0, IV_BYTES);
        byte[] encrypted = Arrays.copyOfRange(protectedBytes, IV_BYTES, protectedBytes.length);
        try {
            Cipher cipher = Cipher.getInstance(TRANSFORMATION);
            cipher.init(Cipher.DECRYPT_MODE, getExistingKey(keyAlias),
                    new GCMParameterSpec(GCM_TAG_BITS, iv));
            return cipher.doFinal(encrypted);
        } finally {
            Arrays.fill(iv, (byte) 0);
            Arrays.fill(encrypted, (byte) 0);
        }
    }
}
