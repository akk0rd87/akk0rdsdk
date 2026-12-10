package org.akkord.lib

import android.app.Activity
import android.util.Log
import com.google.android.gms.games.AuthenticationResult
import com.google.android.gms.games.GamesSignInClient
import com.google.android.gms.games.PlayGames
import com.google.android.gms.games.PlayGamesSdk
import com.google.android.gms.games.SnapshotsClient.DataOrConflict
import com.google.android.gms.games.achievement.Achievement
import com.google.android.gms.games.leaderboard.LeaderboardVariant
import com.google.android.gms.games.playergameevent.PlayerGameEvent
import com.google.android.gms.games.snapshot.Snapshot
import com.google.android.gms.games.snapshot.SnapshotMetadata
import com.google.android.gms.games.snapshot.SnapshotMetadataChange
import com.google.android.gms.tasks.Continuation
import com.google.android.gms.tasks.OnCompleteListener
import com.google.android.gms.tasks.Task
import com.google.android.gms.tasks.TaskCompletionSource

class PlayServicesManager(
    private val activity: Activity,
    private val useSnapshot: Boolean,
    private val playServicesObserver: PlayServicesObserver,
) {
    init {
        PlayGamesSdk.initialize(activity)
    }

    private val gamesSignInClient: GamesSignInClient = PlayGames.getGamesSignInClient(activity)
    // Загрузка снапшота идёт или прошла. Сбрасывается, если загрузка не удалась: тогда её повторит следующий
    // onConnected (signInSilently вызывается в onResume, то есть при каждом возврате в приложение). Пока снапшот
    // не загружен, ядро его не сохраняет, чтобы не затереть облако данными без решений с других устройств.
    @Volatile
    private var initialSnapshotLoadStarted = false
    @Volatile
    private var connected = false
    // Облако, каким этот процесс его последний раз прочитал или записал (null - ещё не читал). Процесс живёт в фоне
    // днями, а другое устройство за это время пишет своё: перед записью облако сравнивается с этим, и изменённое
    // где-то ещё не затирается, а отдаётся игре (onSnapshotReceived) - она сольёт и сохранит снова.
    @Volatile
    private var lastKnown: ByteArray? = null

    private fun onSnapshotLoadFailed() {
        Log.d(Utils.TAG, "loadSnapshot failed, will retry on the next connect")
        initialSnapshotLoadStarted = false
    }

    fun loadSnapshot() {
        try {
            Log.d(Utils.TAG, "loadSnapshot")
            waitForClosedAndOpen().addOnCompleteListener { openTask ->
                if (!openTask.isSuccessful) {
                    // STATUS_SNAPSHOT_CONTENTS_UNAVAILABLE (4002) and similar errors land here.
                    // SnapshotCoordinator.createOpenListener already called setClosed(), so state is clean.
                    Utils.handleException(openTask.exception, "loadSnapshot: waitForClosedAndOpen failed")
                    onSnapshotLoadFailed()
                    return@addOnCompleteListener
                }
                val result = openTask.result
                if (result != null) {
                    val wasConflict = (if (result.isConflict) 1 else 0)

                    if (wasConflict > 0) {
                        Log.i(Utils.TAG, "IS CONFLICT !!!")
                    }

                    processSnapshotOpenResult(result, 0)
                        .addOnCompleteListener { task ->
                            try {
                                if (!task.isSuccessful) {
                                    Utils.handleException(task.exception, "loadSnapshot: processSnapshotOpenResult failed")
                                    onSnapshotLoadFailed()
                                    return@addOnCompleteListener
                                }

                                val snapshot = task.getResult()

                                if (snapshot == null) {
                                    Log.w(
                                        Utils.TAG,
                                        "Conflict was not resolved automatically, waiting for user to resolve."
                                    )
                                } else {
                                    try {
                                        //readSavedGame(snapshot);
                                        val data = snapshot.snapshotContents.readFully()
                                        Log.i(Utils.TAG, "Snapshot loaded. Size: " + data.size)
                                        lastKnown = data
                                        onSnapshotReceived(data)
                                    } catch (e: Exception) {
                                        Log.e(Utils.TAG, "Error while reading snapshot contents: " + e.message)
                                        onSnapshotLoadFailed()
                                    }

                                    SnapshotCoordinator.getInstance().discardAndClose(getSnapshotsClient(), snapshot)
                                        .addOnFailureListener { e ->
                                            Utils.handleException(e, "There was a problem discarding the snapshot!")
                                        }
                                }
                            } catch (e: Exception) {
                                Utils.handleException(e, "processSnapshotOpenResult: addOnCompleteListener")
                                onSnapshotLoadFailed()
                            }
                        }
                } else {
                    onSnapshotLoadFailed()
                }
            }
        }
        catch(e: Exception) {
            Utils.handleException(e, "loadSnapshot")
            onSnapshotLoadFailed()
        }
    }

    fun signInSilently() {
        try {
            Log.d(Utils.TAG, "signInSilently")
            gamesSignInClient.isAuthenticated()
                .addOnCompleteListener { authTask: Task<AuthenticationResult?>? ->
                    try {
                        if (isAuthenticated(authTask)) {
                            // Continue with Play Games Services
                            onConnected()
                        } else {
                            // If authentication fails, either disable Play Games Services
                            // integration or
                            // display a login button to prompt players to sign in.
                            // Use`gamesSignInClient.signIn()` when the login button is clicked.
                            onDisconnected()
                        }
                    }
                    catch(e: Exception) {
                        Utils.handleException(e, "signInSilently: addOnCompleteListener")
                    }
                }
        }
        catch(e: Exception) {
            Utils.handleException(e, "signInSilently")
        }
    }

    fun startSignInIntent() {
        try {
            Log.d(Utils.TAG, "startSignInIntent")
            gamesSignInClient
                .signIn()
                .addOnCompleteListener { authTask: Task<AuthenticationResult?>? ->
                    try {
                        if (isAuthenticated(authTask)) {
                            // sign in successful
                            onConnected()
                        } else {
                            // sign in failed
                            onDisconnected()
                        }
                    }
                    catch(e: Exception) {
                        Utils.handleException(e, "startSignInIntent: addOnCompleteListener")
                    }
                }
        }
        catch(e: Exception) {
            Utils.handleException(e, "startSignInIntent")
        }
    }

    fun submitScore(leaderboardId: String, value: Long) {
        try {
            Log.d(Utils.TAG, "submitScore $leaderboardId: $value")
            getLeaderboardsClient().submitScore(leaderboardId, value)
        }
        catch(e: Exception) {
            Utils.handleException(e, "submitScore")
        }
    }

    // Game Stats (Gamer Profile): recordGameStatsEvent only buffers the event locally, no
    // network call happens until uploadGameStatsEvents() is called — call it once after
    // recording the events for a given update, not after every single recordGameStatsEvent call.
    // Event/property names are entirely up to the caller (must match the schema declared in
    // Play Console for that specific game) — this manager stays agnostic to what they mean.
    fun recordGameStatsEvent(eventName: String, vararg properties: Pair<String, Any>) {
        try {
            Log.d(Utils.TAG, "recordGameStatsEvent $eventName ${properties.toMap()}")
            val builder = PlayerGameEvent.Builder(eventName)
            properties.forEach { (key, value) ->
                when (value) {
                    is Long -> builder.addProperty(key, value)
                    is Int -> builder.addProperty(key, value.toLong())
                    is Double -> builder.addProperty(key, value)
                    is String -> builder.addProperty(key, value)
                    is Boolean -> builder.addProperty(key, value)
                    else -> throw IllegalArgumentException("Unsupported Game Stats property type for '$key': ${value::class}")
                }
            }
            getGameStatsClient().recordEvent(builder.build())
        }
        catch(e: Exception) {
            Utils.handleException(e, "recordGameStatsEvent")
        }
    }

    fun uploadGameStatsEvents() {
        try {
            Log.d(Utils.TAG, "uploadGameStatsEvents")
            getGameStatsClient().requestEventsUpload()
        }
        catch(e: Exception) {
            Utils.handleException(e, "uploadGameStatsEvents")
        }
    }

    fun showLeaderboards() {
        try {
            Log.d(Utils.TAG, "showLeaderboards")
            Utils.logFirebasePlayServicesAction("show_leaderboards", null)
            getLeaderboardsClient().allLeaderboardsIntent.addOnSuccessListener { intent ->
                try {
                    activity.startActivityForResult(intent, RC_UNUSED)
                }
                catch(e: Exception) {
                    Utils.handleException(e, "showLeaderboards: addOnSuccessListener")
                }
            }
        }
        catch(e: Exception) {
            Utils.handleException(e, "showLeaderboards")
        }
    }

    fun showAchievements() {
        try {
            Log.d(Utils.TAG, "showAchievements")
            Utils.logFirebasePlayServicesAction("show_achievements", null)
            getAchievementsClient().achievementsIntent.addOnSuccessListener { intent ->
                try {
                    activity.startActivityForResult(intent, RC_UNUSED)
                }
                catch(e: Exception) {
                    Utils.handleException(e, "showAchievements: addOnSuccessListener")
                }
            }
        }
        catch(e: Exception) {
            Utils.handleException(e, "showAchievements")
        }
    }

    fun incrementAchievement(code: String, value: Int) {
        try {
            Log.d(Utils.TAG, "incrementAchievement $code=$value")
            getAchievementsClient().increment(code, value)
        }
        catch(e: Exception) {
            Utils.handleException(e, "incrementAchievement")
        }
    }

    fun revealAchievement(code: String) {
        try {
            Log.d(Utils.TAG, "revealAchievement $code")
            getAchievementsClient().reveal(code)
        }
        catch(e: Exception) {
            Utils.handleException(e, "revealAchievement")
        }
    }

    fun achievementSetSteps(code: String, value: Int) {
        try {
            Log.d(Utils.TAG, "achievementSetSteps $code=$value")
            getAchievementsClient().setSteps(code, value)
        }
        catch(e: Exception) {
            Utils.handleException(e, "achievementSetSteps")
        }
    }

    fun unlockAchievement(code: String) {
        try {
            Log.d(Utils.TAG, "unlockAchievement $code")
            Utils.logFirebasePlayServicesAction("unlock_achievement", code)
            getAchievementsClient().unlock(code)
        }
        catch(e: Exception) {
            Utils.handleException(e, "unlockAchievement")
        }
    }

    /**
     * Загружает id разблокированных достижений текущего игрока: [forceReload] — с сервера, иначе из кэша Play Games
     * (кэш может ещё относиться к прежнему аккаунту сразу после его смены). callback вызывается на главном потоке;
     * null — загрузить не удалось.
     */
    fun loadUnlockedAchievements(forceReload: Boolean, callback: (Set<String>?) -> Unit) {
        try {
            getAchievementsClient().load(forceReload).addOnCompleteListener { task ->
                val unlocked = try {
                    if (task.isSuccessful) {
                        task.result?.get()?.let { buffer ->
                            try {
                                buffer.filter { it.state == Achievement.STATE_UNLOCKED }
                                    .mapTo(HashSet()) { it.achievementId }
                            } finally {
                                buffer.release()
                            }
                        }
                    } else {
                        Utils.handleException(task.exception, "loadUnlockedAchievements")
                        null
                    }
                } catch (e: Exception) {
                    Utils.handleException(e, "loadUnlockedAchievements: addOnCompleteListener")
                    null
                }
                Log.d(Utils.TAG, "loadUnlockedAchievements(force=$forceReload): ${unlocked?.size ?: "failed"}")
                callback(unlocked)
            }
        } catch (e: Exception) {
            Utils.handleException(e, "loadUnlockedAchievements")
            callback(null)
        }
    }

    fun deleteSnapshot() {

    }

    fun showSnapshots() {

    }

    fun isAuthenticated(): Boolean = connected

    fun saveSnapshot(data: ByteArray) {
        Log.d(Utils.TAG, "saveSnapshot: size=${data.size}")
        waitForClosedAndOpen().addOnCompleteListener { task ->
            if (!task.isSuccessful) {
                Utils.handleException(task.exception, "saveSnapshot: waitForClosedAndOpen failed")
                return@addOnCompleteListener
            }
            task.result?.let { result ->
                processSnapshotOpenResult(result, 0)
                    .addOnCompleteListener(object : OnCompleteListener<Snapshot?> {
                        override fun onComplete(task: Task<Snapshot?>) {
                            try {
                                if (!task.isSuccessful) {
                                    Utils.handleException(task.exception, "saveSnapshot: processSnapshotOpenResult failed")
                                    return
                                }

                                val snapshotToWrite =
                                    task.getResult() ?: // No snapshot available yet; waiting on the user to choose one.
                                    return

                                val current = try { snapshotToWrite.snapshotContents.readFully() } catch (e: Exception) { null }
                                val known = lastKnown
                                if (current != null && known != null && !current.contentEquals(known) && !current.contentEquals(data)) {
                                    // Другое устройство записало своё после нашего чтения: не затирать, а отдать игре
                                    // на слияние. Игра, которая облако посреди игры не берёт, при следующей записи
                                    // запишет как раньше (lastKnown уже равен облаку).
                                    Log.i(Utils.TAG, "Snapshot changed elsewhere: given to the game to merge, not overwritten")
                                    lastKnown = current
                                    SnapshotCoordinator.getInstance().discardAndClose(getSnapshotsClient(), snapshotToWrite)
                                        .addOnFailureListener { e -> Utils.handleException(e, "saveSnapshot: discardAndClose") }
                                    onSnapshotReceived(current)
                                    return
                                }

                                Log.d(
                                    Utils.TAG,
                                    "Writing data to snapshot: " + snapshotToWrite.metadata.uniqueName
                                )
                                writeSnapshot(snapshotToWrite, data)
                                    ?.addOnCompleteListener { task ->
                                        try {
                                            if (task.isSuccessful) {
                                                lastKnown = data
                                                Log.i(Utils.TAG, "Snapshot saved. Size: " + data.size)
                                            } else {
                                                Utils.handleException(task.exception, "write_snapshot_error")
                                            }
                                        } catch (e: java.lang.Exception) {
                                            Utils.handleException(e, "writeSnapshot: addOnCompleteListener")
                                        }
                                    }
                            } catch (e: java.lang.Exception) {
                                Utils.handleException(e, "saveSnapshot")
                            }
                        }
                    })
            }
        }
    }

    fun loadLeaderboardScoreAsync(leaderboardId: String, callback: (Long) -> Boolean) {
        getLeaderboardsClient().loadCurrentPlayerLeaderboardScore(
            leaderboardId,
            LeaderboardVariant.TIME_SPAN_ALL_TIME,
            LeaderboardVariant.COLLECTION_PUBLIC).addOnCompleteListener { task ->
                if(task.isSuccessful) {
                    var score = 0L
                    try {
                        score = task.getResult().get()?.rawScore ?: 0L
                    }
                    catch(e: Exception) {
                        Log.d(Utils.TAG, e.toString())
                    }
                    Log.d(Utils.TAG, "Loaded score for $leaderboardId = $score")
                    val result = callback(score)
                    Log.d(Utils.TAG, "Result of loadLeaderboardScoreAsync callback $result")
                }
        }
    }

    private fun writeSnapshot(snapshot: Snapshot, data: ByteArray): Task<SnapshotMetadata?>? {
        // Set the data payload for the snapshot.
        try {
            snapshot.snapshotContents.writeBytes(data)

            // Save the snapshot.
            val metadataChange = SnapshotMetadataChange.Builder()
                .setDescription("Modified data at: ")
                .build()

            return SnapshotCoordinator.getInstance().commitAndClose(getSnapshotsClient(), snapshot, metadataChange)
        }
        catch(e: Exception) {
            Utils.handleException(e, "writeSnapshot")
        }
        return null
    }


    private fun processSnapshotOpenResult(result: DataOrConflict<Snapshot?>, retryCount: Int): Task<Snapshot?> {
        if (!result.isConflict) {
            // There was no conflict, so return the result of the source.
            val source = TaskCompletionSource<Snapshot?>()
            source.setResult(result.getData())
            return source.getTask()
        }

        val conflict = result.conflict

        // always take a server version
        val resolvedSnapshot = conflict!!.snapshot

        return getSnapshotsClient()
            .resolveConflict(conflict.conflictId, resolvedSnapshot)
            .continueWithTask<Snapshot?>(
                object : Continuation<DataOrConflict<Snapshot?>?, Task<Snapshot?>?> {
                    @Throws(java.lang.Exception::class)
                    override fun then(
                        task: Task<DataOrConflict<Snapshot?>?>
                    ): Task<Snapshot?> {
                        if (!task.isSuccessful) {
                            // SNAPSHOT_CONFLICT_MISSING (26576): the conflict was already resolved
                            // elsewhere (another device/session). Treat as no data — return null
                            // so the caller skips reading and proceeds to close.
                            Log.w(Utils.TAG, "resolveConflict failed (conflict may be gone): ${task.exception?.message}")
                            // IMPORTANT: resolveConflict was called directly on GMS (not through
                            // SnapshotCoordinator), so the coordinator still considers the file
                            // "opened". We must call discardAndClose to release the CountDownLatch;
                            // otherwise the next waitForClosedAndOpen() will deadlock.
                            SnapshotCoordinator.getInstance()
                                .discardAndClose(getSnapshotsClient(), resolvedSnapshot)
                                .addOnFailureListener { e ->
                                    Utils.handleException(e, "resolveConflict: discardAndClose failed")
                                }
                            val source = TaskCompletionSource<Snapshot?>()
                            source.setResult(null)
                            return source.getTask()
                        }
                        // Resolving the conflict may cause another conflict,
                        // so recurse and try another resolution.
                        if (retryCount < MAX_SNAPSHOT_RESOLVE_RETRIES) {
                            return processSnapshotOpenResult(task.getResult()!!, retryCount + 1)
                        } else {
                            throw java.lang.Exception("Could not resolve snapshot conflicts")
                        }
                    }
                })
    }

    private fun waitForClosedAndOpen(): Task<DataOrConflict<Snapshot?>?> =
        SnapshotCoordinator.getInstance()
            .waitForClosed(SAVED_GAME)
            .addOnFailureListener { e -> Utils.handleException(e, "There was a problem waiting for the file to close!") }
            .continueWithTask<DataOrConflict<Snapshot?>?> {
                val openTask =
                    SnapshotCoordinator.getInstance().open(getSnapshotsClient(), SAVED_GAME, true)
                openTask.addOnFailureListener { e -> Utils.handleException(e, "error_opening_filename") }
            }

    private fun isAuthenticated(authTask: Task<AuthenticationResult?>?) =
        authTask?.isSuccessful == true && authTask.getResult()?.isAuthenticated == true

    private fun onDisconnected() {
        connected = false
        Log.d(Utils.TAG, "onDisconnected")
        try {
            playServicesObserver.onPlayServicesDisconnected()
        } catch(e: Exception) {
            Utils.handleException(e, "onDisconnected")
        } catch(e: UnsatisfiedLinkError) {
            Utils.handleException(e, "onDisconnected")
        }
    }

    private fun onConnected() {
        connected = true
        Log.d(Utils.TAG, "onConnected")
        try {
            playServicesObserver.onPlayServicesConnected()
        } catch(e: Exception) {
            Utils.handleException(e, "onConnected")
        } catch(e: UnsatisfiedLinkError) {
            Utils.handleException(e, "onConnected")
        }

        if(useSnapshot && !initialSnapshotLoadStarted) {
            initialSnapshotLoadStarted = true
            try {
                loadSnapshot()
            }
            catch (e: Exception) {
                Log.e(Utils.TAG, e.toString())
            }
        }
    }

    private fun onSnapshotReceived(array: ByteArray) {
        Log.d(Utils.TAG, "onSnapshotReceived: size=${array.size}")
        try {
            playServicesObserver.onSnapshotReceived(array, array.size)
        } catch(e: Exception) {
            Utils.handleException(e, "onSnapshotReceived")
        } catch(e: UnsatisfiedLinkError) {
            Utils.handleException(e, "onSnapshotReceived")
        }
    }

    private fun getSnapshotsClient() = PlayGames.getSnapshotsClient(activity)
    private fun getLeaderboardsClient() = PlayGames.getLeaderboardsClient(activity)
    private fun getAchievementsClient() = PlayGames.getAchievementsClient(activity);
    private fun getGameStatsClient() = PlayGames.getGameStatsClient(activity)

    private companion object {
        const val SAVED_GAME = "default_saved_game"
        const val RC_UNUSED = 5001
        const val MAX_SNAPSHOT_RESOLVE_RETRIES = 40
    }
}