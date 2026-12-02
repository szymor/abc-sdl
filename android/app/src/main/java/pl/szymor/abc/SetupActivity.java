package pl.szymor.abc;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.database.Cursor;
import android.graphics.Color;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Bundle;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;
import android.os.StatFs;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import java.io.BufferedReader;
import java.io.IOException;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.atomic.AtomicBoolean;

/**
 * First-run / content management screen.  The APK deliberately contains no
 * game data, so the user selects the folder extracted from their own CD and
 * the app copies it into private storage.
 */
public class SetupActivity extends Activity {
    private static final int REQ_DATA = 1001;
    private static final int REQ_IMAGE = 1002;

    private final ExecutorService executor = Executors.newSingleThreadExecutor();
    private volatile AtomicBoolean cancel = new AtomicBoolean(false);

    private boolean manage;
    private ContentImporter.Plan plan;
    private TextView summary;
    private TextView status;
    private ProgressBar progress;
    private Button pickData;
    private Button pickImage;
    private Button importButton;
    private Button playButton;
    private Button removeButton;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        manage = getIntent().getBooleanExtra("manage", false);
        if (savedInstanceState == null) {
            // Leftovers from an interrupted import.  An in-progress import is
            // cancelled in onDestroy, so this is safe on a fresh activity.
            ContentStore.deleteRecursive(ContentStore.stagingAbc(this));
            ContentStore.deleteRecursive(ContentStore.backupAbc(this));
        }

        if (!manage && ContentStore.hasContent(this)) {
            startGame();
            return;
        }

        setContentView(buildUi());
        refreshUi();
    }

    private View buildUi() {
        ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(true);
        scroll.setBackgroundColor(Color.rgb(255, 248, 225));

        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setPadding(dp(24), dp(24), dp(24), dp(24));
        scroll.addView(root, new ScrollView.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        TextView title = new TextView(this);
        title.setText(R.string.setup_title);
        title.setTextColor(Color.rgb(198, 40, 40));
        title.setTextSize(30);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        root.addView(title, matchWrap());

        TextView intro = new TextView(this);
        intro.setText(ContentStore.hasContent(this)
                ? R.string.setup_manage_intro : R.string.setup_intro);
        intro.setTextColor(Color.rgb(40, 40, 40));
        intro.setTextSize(16);
        intro.setPadding(0, dp(12), 0, dp(12));
        root.addView(intro, matchWrap());

        summary = new TextView(this);
        summary.setTextSize(15);
        summary.setTextColor(Color.rgb(60, 60, 60));
        summary.setPadding(0, dp(8), 0, dp(8));
        root.addView(summary, matchWrap());

        status = new TextView(this);
        status.setTextSize(15);
        status.setTextColor(Color.rgb(60, 60, 60));
        status.setPadding(0, dp(4), 0, dp(8));
        root.addView(status, matchWrap());

        progress = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        progress.setMax(1000);
        progress.setVisibility(View.GONE);
        root.addView(progress, matchWrap());

        playButton = button(R.string.setup_play, v -> startGame());
        root.addView(playButton, buttonParams());

        // A CD image is read in place (no copy); a folder is imported.
        pickImage = button(R.string.setup_pick_image, v -> pickImageFile());
        root.addView(pickImage, buttonParams());

        pickData = button(R.string.setup_pick_data, v -> pickFolder(REQ_DATA));
        root.addView(pickData, buttonParams());

        importButton = button(R.string.setup_import, v -> startImport());
        root.addView(importButton, buttonParams());

        removeButton = button(R.string.setup_remove, v -> confirmRemove());
        root.addView(removeButton, buttonParams());

        // Port addition (R9): licences of the bundled libraries and the
        // game-content note, from assets/THIRD-PARTY-NOTICES.txt.
        Button notices = button(R.string.setup_licenses, v -> showNotices());
        root.addView(notices, buttonParams());

        TextView helpTitle = new TextView(this);
        helpTitle.setText(R.string.setup_help_title);
        helpTitle.setTextSize(17);
        helpTitle.setTypeface(Typeface.DEFAULT_BOLD);
        helpTitle.setPadding(0, dp(20), 0, dp(6));
        root.addView(helpTitle, matchWrap());

        TextView help = new TextView(this);
        help.setText(R.string.setup_help_text);
        help.setTextSize(15);
        help.setTextColor(Color.rgb(70, 70, 70));
        root.addView(help, matchWrap());

        return scroll;
    }

    private void showNotices() {
        StringBuilder text = new StringBuilder();
        try (BufferedReader in = new BufferedReader(new InputStreamReader(
                getAssets().open("THIRD-PARTY-NOTICES.txt"), StandardCharsets.UTF_8))) {
            String line;
            while ((line = in.readLine()) != null)
                text.append(line).append('\n');
        } catch (IOException e) {
            text.append(getString(R.string.setup_licenses_missing));
        }
        TextView body = new TextView(this);
        body.setText(text);
        body.setTextSize(12);
        body.setTypeface(Typeface.MONOSPACE);
        body.setTextIsSelectable(true);
        body.setPadding(dp(16), dp(12), dp(16), dp(12));
        ScrollView scroll = new ScrollView(this);
        scroll.addView(body);
        new AlertDialog.Builder(this)
                .setTitle(R.string.setup_licenses)
                .setView(scroll)
                .setPositiveButton(android.R.string.ok, null)
                .show();
    }

    private Button button(int text, View.OnClickListener listener) {
        Button b = new Button(this);
        b.setText(text);
        b.setAllCaps(false);
        b.setTextSize(16);
        b.setOnClickListener(listener);
        return b;
    }

    private LinearLayout.LayoutParams matchWrap() {
        return new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
    }

    private LinearLayout.LayoutParams buttonParams() {
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(52));
        p.topMargin = dp(10);
        return p;
    }

    private int dp(int value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }

    private void pickFolder(int requestCode) {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION
                | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION
                | Intent.FLAG_GRANT_PREFIX_URI_PERMISSION);
        try {
            startActivityForResult(intent, requestCode);
        } catch (Exception e) {
            toast("Brak wyboru folderów na tym urządzeniu.");
        }
    }

    private void pickImageFile() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("*/*");   // .mdf and .bin have no registered MIME type
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION
                | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
        try {
            startActivityForResult(intent, REQ_IMAGE);
        } catch (Exception e) {
            toast("Brak wyboru plików na tym urządzeniu.");
        }
    }

    /** Check the picked image off the UI thread, then use it. */
    private void useImage(Uri uri) {
        setBusy(true);
        status.setText(R.string.setup_checking_image);
        executor.execute(() -> {
            String error;
            String name = displayName(uri);
            try (ParcelFileDescriptor pfd = getContentResolver().openFileDescriptor(uri, "r")) {
                error = pfd == null ? "Nie można otworzyć pliku."
                        : DiscImageProbe.check(pfd.getFileDescriptor());
            } catch (Exception e) {
                error = "Nie można otworzyć pliku: " + e.getMessage();
            }
            final String problem = error;
            runOnUiThread(() -> {
                setBusy(false);
                if (problem != null) {
                    status.setText(problem);
                    toast(problem);
                    try {
                        getContentResolver().releasePersistableUriPermission(uri,
                                Intent.FLAG_GRANT_READ_URI_PERMISSION);
                    } catch (Exception ignored) {
                    }
                    return;
                }
                ContentStore.saveImage(this, uri, name);
                plan = null;
                status.setText(R.string.setup_image_ready);
                refreshUi();
                if (ContentStore.hasImportedFolder(this))
                    offerRemoveCopy();
            });
        });
    }

    /** The imported copy is no longer needed once the image is read in place. */
    private void offerRemoveCopy() {
        long bytes = ContentStore.treeSize(ContentStore.abcDir(this));
        new AlertDialog.Builder(this)
                .setTitle(R.string.setup_remove_copy_title)
                .setMessage(getString(R.string.setup_remove_copy_text,
                        String.format(Locale.ROOT, "%.0f MB", bytes / (1024.0 * 1024.0))))
                .setNegativeButton(R.string.setup_keep, null)
                .setPositiveButton(R.string.setup_remove_copy, (d, w) -> {
                    ContentStore.deleteRecursive(ContentStore.abcDir(this));
                    refreshUi();
                })
                .show();
    }

    private String displayName(Uri uri) {
        try (Cursor c = getContentResolver().query(uri,
                new String[]{OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            if (c != null && c.moveToFirst() && !c.isNull(0))
                return c.getString(0);
        } catch (Exception ignored) {
        }
        String last = uri.getLastPathSegment();
        return last != null ? last : "?";
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (resultCode != RESULT_OK || data == null || data.getData() == null) {
            return;
        }
        Uri uri = data.getData();
        try {
            getContentResolver().takePersistableUriPermission(uri,
                    Intent.FLAG_GRANT_READ_URI_PERMISSION);
        } catch (Exception ignored) {
        }

        if (requestCode == REQ_IMAGE) {
            useImage(uri);
            return;
        }
        if (requestCode == REQ_DATA) {
            ContentImporter.Plan inspected = ContentImporter.inspect(this, uri);
            if (!inspected.hasAbc()) {
                toast(inspected.error != null ? inspected.error : "Nieprawidłowy folder.");
                return;
            }
            plan = inspected;
            refreshUi();
        }
    }

    private void refreshUi() {
        boolean has = ContentStore.hasContent(this);
        if (has) {
            summary.setText(ContentStore.describe(this));
        } else if (plan != null) {
            StringBuilder sb = new StringBuilder();
            if (plan.hasAbc()) {
                sb.append("Dane gry: ").append(plan.frmCount).append(" scen FRM");
                sb.append(" • ").append(plan.wavCount).append(" WAV");
                sb.append(" • ").append(plan.aviCount).append(" AVI");
                sb.append(" • ").append(plan.midiCount).append(" MIDI");
            }
            if (plan.bytes > 0) {
                sb.append("\nRozmiar do skopiowania: ")
                        .append(String.format(Locale.ROOT, "%.1f MB", plan.bytes / (1024.0 * 1024.0)));
            }
            if (plan.error != null) {
                sb.append('\n').append(plan.error);
            } else {
                sb.append('\n').append(getString(R.string.setup_import_hint));
            }
            summary.setText(sb.toString());
        } else {
            summary.setText(R.string.setup_no_selection);
        }

        importButton.setEnabled(plan != null && plan.hasAbc());
        playButton.setEnabled(has);
        pickData.setEnabled(true);
        pickImage.setEnabled(true);
        importButton.setVisibility(has && plan == null ? View.GONE : View.VISIBLE);
        playButton.setVisibility(has ? View.VISIBLE : View.GONE);
        removeButton.setVisibility(has || ContentStore.hasImportedFolder(this)
                ? View.VISIBLE : View.GONE);
        progress.setVisibility(View.GONE);
    }

    private void startImport() {
        if (plan == null || !plan.hasAbc()) {
            toast(getString(R.string.setup_no_selection));
            return;
        }

        long existing = ContentStore.treeSize(ContentStore.abcDir(this))
                + ContentStore.treeSize(ContentStore.addonDir(this));
        long incoming = plan.bytes > 0 ? plan.bytes : 650L * 1024 * 1024;
        long required = incoming + existing + 100L * 1024 * 1024;
        try {
            StatFs stat = new StatFs(ContentStore.baseDir(this).getAbsolutePath());
            long available = stat.getAvailableBytes();
            if (available < required) {
                toast(getString(R.string.setup_space_warning, String.format(Locale.ROOT,
                        "%.0f MB", (required - existing) / (1024.0 * 1024.0))));
                return;
            }
        } catch (Exception ignored) {
        }

        final AtomicBoolean cancelFlag = new AtomicBoolean(false);
        cancel = cancelFlag;
        setBusy(true);
        status.setText(R.string.setup_importing);
        progress.setVisibility(View.VISIBLE);
        progress.setProgress(0);

        executor.execute(() -> {
            ContentImporter.Result result = ContentImporter.importPlan(this, plan,
                    (done, total, files, name) -> runOnUiThread(() -> {
                        if (total > 0) {
                            progress.setProgress((int) Math.min(1000, done * 1000 / total));
                        }
                        status.setText(getString(R.string.setup_importing) + " " + name);
                    }), cancelFlag);
            runOnUiThread(() -> {
                setBusy(false);
                progress.setVisibility(View.GONE);
                if (result.ok) {
                    // The imported folder replaces a previously chosen image.
                    ContentStore.clearImage(this);
                    status.setText(result.message);
                    plan = null;
                    refreshUi();
                    toast(result.message);
                } else {
                    status.setText(getString(R.string.setup_import_failed) + " " + result.message);
                    toast(getString(R.string.setup_import_failed));
                }
            });
        });
    }

    private void setBusy(boolean busy) {
        pickData.setEnabled(!busy);
        pickImage.setEnabled(!busy);
        importButton.setEnabled(!busy);
        playButton.setEnabled(!busy && ContentStore.hasContent(this));
        if (busy) {
            getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        } else {
            getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        }
    }

    private void confirmRemove() {
        new AlertDialog.Builder(this)
                .setTitle(R.string.setup_remove)
                .setMessage(R.string.setup_remove_confirm)
                .setNegativeButton(R.string.setup_cancel, null)
                .setPositiveButton(R.string.setup_remove, (d, w) -> {
                    ContentStore.removeContent(this);
                    plan = null;
                    status.setText("");
                    refreshUi();
                })
                .show();
    }

    private void startGame() {
        if (!ContentStore.hasContent(this)) {
            toast(getString(R.string.setup_no_selection));
            return;
        }
        Intent intent = new Intent(this, AbcActivity.class);
        String start = getIntent().getStringExtra("start");
        if (start != null && !start.isEmpty())
            intent.putExtra("start", start);
        intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK);
        startActivity(intent);
        finish();
    }

    private void toast(String text) {
        Toast.makeText(this, text, Toast.LENGTH_LONG).show();
    }

    @Override
    protected void onDestroy() {
        cancel.set(true);
        executor.shutdownNow();
        super.onDestroy();
    }
}
