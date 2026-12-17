// Compile separately against the official EPUBCheck 5.4.0 JAR. No runtime dependency.
import com.adobe.epubcheck.api.EPUBLocation;
import com.adobe.epubcheck.api.EpubCheck;
import com.adobe.epubcheck.api.MasterReport;
import com.adobe.epubcheck.messages.Message;
import com.adobe.epubcheck.util.FeatureEnum;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.util.*;

public final class Oracle extends MasterReport implements AutoCloseable {
    private final List<String> findings = new ArrayList<>();

    @Override protected void message(Message m, EPUBLocation loc, Object... args) {
        String severity = m.getSeverity().toString();
        if (severity.equals("ERROR") || severity.equals("FATAL") || severity.equals("WARNING")) {
            findings.add(severity + ":" + m.getID());
        }
    }
    @Override public void info(String path, FeatureEnum feature, String value) {}
    @Override public void initialize() {}
    @Override public int generate() { return 0; }

    // One UTF-8 path per line. The output contains timings and codes only.
    public static void main(String[] args) throws IOException {
        System.err.println("EPUBCheck " + EpubCheck.version());
        BufferedReader input = new BufferedReader(new InputStreamReader(System.in, StandardCharsets.UTF_8));
        for (String path; (path = input.readLine()) != null;) {
            long start = System.nanoTime();
            try (Oracle report = new Oracle()) {
                new EpubCheck(new File(path), report).doValidate();
                System.out.println((System.nanoTime() - start) + "\t" + String.join(",", report.findings));
            } catch (RuntimeException e) {
                System.out.println("-1\t" + e.getClass().getSimpleName());
            }
        }
    }
}
