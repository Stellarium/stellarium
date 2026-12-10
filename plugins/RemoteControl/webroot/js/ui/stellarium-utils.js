/* ========================================================================
 * stellarium-utils.js - Shared Stellarium Utilities
 * ========================================================================
 * 
 * This module provides shared utility functions for Stellarium Remote Control.
 * Used by gpcontroller.js, skyculture.js, and skyculture-stats.js to avoid
 * code duplication and ensure consistent behavior.
 * 
 * Features:
 * - FOV management with smooth transitions
 * - Object navigation (constellations, asterisms, zodiac signs, stars, lunar mansions)
 * - Constellation isolation with state preservation
 * - Automatic selection clearing to prevent view conflicts
 * - View state save/restore (FOV and display settings)
 * - Event-based synchronization for button state updates
 * - Universal object navigation with intelligent ID parsing
 * - Solar system object special handling (direct focus bypassing search)
 * 
 * Technical Implementation:
 * - Uses ConstellationMgr.isolateSelected + flagConstellationPick for isolation
 * - Preserves previous display states (lines, boundaries, labels, art, FOV)
 * - Restores states when isolation is cleared
 * - Tracks currently isolated constellation globally
 * - Clears any existing object selection before new navigation
 * - Emits 'objectSelected' event for bidirectional UI synchronization
 * - Parses object IDs (HIP, NGC, NAME, etc.) for accurate Stellarium lookup
 * - Bypasses /api/objects/find for solar system objects to avoid moon confusion
 * 
 * Events Emitted:
 * - objectSelected: Triggered when an object is selected/navigated to
 *   Data: { name: string, id: string, type: string }
 * 
 * @module stellarium-utils
 * @requires jquery
 * @requires api/remotecontrol
 * @requires api/viewcontrol
 * @requires api/actions
 * @requires api/properties
 * 
 * @author kutaibaa akraa (GitHub: @kutaibaa-akraa)
 * @date 2026-04-16
 * @license GPLv2+
 * @version 3.0.0
 * 
 * ======================================================================== */

define(["jquery", "api/remotecontrol", "api/viewcontrol", "api/actions", "api/properties"],
    function($, rc, viewcontrol, actions, propApi) {
    "use strict";

    // =====================================================================
    // PRIVATE VARIABLES
    // =====================================================================

    /**
     * Saved constellation display states before isolation.
     * Used to restore original view when isolation is cleared.
     * @type {Object}
     */
    var savedConstellationStates = {
        linesDisplayed: null,
        boundariesDisplayed: null,
        labelsDisplayed: null,
        artDisplayed: null,
        fov: null
    };
    
    /**
     * Track current isolated constellation.
     * Used for toggle logic and state queries.
     * @type {string|null}
     */
    var currentIsolatedConstellation = null;
    
    /**
     * Flag indicating if state has been saved.
     * Prevents saving multiple times during same isolation session.
     * @type {boolean}
     */
    var hasSavedState = false;

    /**
     * Translation function from remotecontrol module.
     * Provides consistent i18n across all utilities.
     * @type {Function}
     */
    var tr = rc.tr;

    /**
     * Solar system object name mapping.
     * Maps 'NAME X' format from index.json to standard English names
     * used by Stellarium's search/focus API.
     * @type {Object.<string, string>}
     */
    var SOLAR_SYSTEM_DEFAULT_NAMES = {
        'NAME Sun': 'Sun',
        'NAME Moon': 'Moon',
        'NAME Mercury': 'Mercury',
        'NAME Venus': 'Venus',
        'NAME Earth': 'Earth',
        'NAME Mars': 'Mars',
        'NAME Jupiter': 'Jupiter',
        'NAME Saturn': 'Saturn',
        'NAME Uranus': 'Uranus',
        'NAME Neptune': 'Neptune',
        'NAME Pluto': 'Pluto'
    };

    // =====================================================================
    // HELPER FUNCTIONS
    // =====================================================================

		/**
		 * Escape HTML special characters to prevent XSS.
		 * 
		 * @param {string} str - String to escape
		 * @returns {string} Escaped string safe for HTML insertion
		 */
		function escapeHtml(str) {
				if (!str) return '';
				return String(str)
						.replace(/&/g, '&amp;')
						.replace(/</g, '&lt;')
						.replace(/>/g, '&gt;')
						.replace(/"/g, '&quot;')
						.replace(/'/g, '&#39;');
		}

    /**
     * Shows a temporary notification message that auto-dismisses after 2 seconds.
     * Used for user feedback during navigation actions.
     * 
     * @param {string} message - Message to display
     */
		function showNotification(message) {
				var escapedMessage = escapeHtml(message);
				var $notification = $(
						'<div class="notification-message" style="position:fixed;top:20px;right:20px;' +
						'padding:10px 15px;background:linear-gradient(#6B6E70, #3A3C3E);color:#fff;' +
						'border-radius:5px;z-index:9999;box-shadow:0 2px 10px rgba(0,0,0,0.3);">' + 
						escapedMessage + '</div>'
				);
				$("body").append($notification);
				setTimeout(function() {
						$notification.fadeOut(function() {$notification.remove(); });
				}, 2000);
		}

    /**
     * Clears any currently selected object to prevent view conflicts.
     * This is called before navigating to a new object to ensure
     * that the view doesn't snap back to a previously selected object.
     */
    function clearSelection() {
        rc.postCmd("/api/main/focus", { target: "", mode: "zoom" }, null, function() {});
    }

    /**
     * Emits an event when an object is selected for bidirectional sync.
     * Allows UI components (buttons, tables) to stay synchronized with
     * the current Stellarium selection state.
     * 
     * @param {string} name - Display name of the object
     * @param {string} id - Unique identifier (original ID from index.json)
     * @param {string} type - Object type: "constellation", "asterism", "zodiac", "star", "lunar"
     * @param {string} displayName - Optional display name for UI
     */
    function emitObjectSelected(name, id, type, displayName) {
        // Ensure we always have a proper ID for matching
        var emitId = id || name;
        var emitName = displayName || name;
        
        $(document).trigger("objectSelected", { 
            name: emitName, 
            id: emitId, 
            type: type,
            originalName: name,
            originalId: id
        });
        console.log("[StelUtils] Emitted objectSelected event:", { name: emitName, id: emitId, type });
    }

    // =====================================================================
    // FOV MANAGEMENT
    // =====================================================================

    /**
     * Gets the current FOV from Stellarium.
     * 
     * @returns {number} Current field of view in degrees
     */
    function getCurrentFov() {
        if (viewcontrol && typeof viewcontrol.getFOV === 'function') {
            return viewcontrol.getFOV();
        }
        return propApi.getStelProp("StelCore.fov") || 60;
    }

    /**
     * Sets the FOV with smooth transition.
     * 
     * @param {number} fov - Target field of view in degrees (0.001389 to 360)
     * @param {number} duration - Transition duration in seconds (default: 2)
     */
    function setFov(fov, duration) {
        duration = duration || 2;
        var targetFov = Math.max(0.001389, Math.min(360, fov));
        
        rc.postCmd("/api/scripts/direct", {
            code: "StelMovementMgr.zoomTo(" + targetFov + ", " + duration + ")",
            useIncludes: false
        });
    }

    /**
     * Resets zoom to default 60°.
     * 
     * @param {number} duration - Transition duration (default: 2)
     */
    function resetZoom(duration) {
        setFov(60, duration || 2);
    }

    // =====================================================================
    // OBJECT NAVIGATION
    // =====================================================================

    /**
     * Centers view on a specific object.
     * Clears any existing selection first to prevent view conflicts.
     * 
     * @param {string} objectName - Name of the object to center on
     * @param {number} duration - Transition duration in seconds (default: 2)
     * @param {string} objectId - Unique identifier for the object (optional)
     * @param {string} objectType - Type of object (optional)
     * @param {function} callback - Optional callback after centering
     */
    function centerOnObject(objectName, duration, objectId, objectType, callback) {
        duration = duration || 2;
        clearSelection();
        
        setTimeout(function() {
            rc.postCmd("/api/scripts/direct", {
                code: "core.moveToObject(\"" + objectName + "\", " + duration + ")",
                useIncludes: false
            }, null, function() {
                if (objectId || objectName) {
                    emitObjectSelected(objectName, objectId || objectName, objectType || "object");
                }
                if (callback) callback();
            });
        }, 50);
    }

		/**
		 * Centers on object and zooms to specified FOV.
		 * Clears any existing selection first.
		 * 
		 * @param {string} objectName - Name of the object
		 * @param {number} zoomFov - Target zoom level (default: 60)
		 * @param {number} duration - Transition duration (default: 2)
		 * @param {string} objectId - Unique identifier for the object (optional)
		 * @param {string} objectType - Type of object (optional)
		 * @param {function} callback - Optional callback after centering and zooming
		 */
		function centerAndZoom(objectName, zoomFov, duration, objectId, objectType, callback) {
				duration = duration || 2;
				zoomFov = zoomFov || 60;
				clearSelection();
				
				setTimeout(function() {
						rc.postCmd("/api/scripts/direct", {
								code: "core.moveToObject(\"" + objectName + "\", " + duration + "); StelMovementMgr.zoomTo(" + zoomFov + ", " + duration + ")",
								useIncludes: false
						}, null, function() {
								// CRITICAL: Emit event with both name and ID for bidirectional sync
								if (objectId || objectName) {
										emitObjectSelected(objectName, objectId || objectName, objectType || "object");
										console.log("[StelUtils] Emitted objectSelected from centerAndZoom:", {
												name: objectName,
												id: objectId || objectName,
												type: objectType || "object"
										});
								}
								if (callback) callback();
						});
				}, 50);
		}

    /**
     * Parse and normalize an object ID for search.
     * Handles various ID formats from index.json common_names section:
     * - NAME Sun, NAME Jupiter (solar system objects)
     * - HIP 12345 (Hipparcos catalog)
     * - M 31 (Messier objects)
     * - NGC 1234, NGC1234 (New General Catalogue)
     * - IC 1234, IC1234 (Index Catalogue)
     * - DSO:xxx (Deep Sky Object)
     * - Bare numbers (interpreted as HIP IDs)
     * 
     * Also extracts native names from cultureData when available for
     * better user feedback in notifications.
     * 
     * @param {string} id - Raw ID from culture file
     * @param {Object} cultureData - Culture data from index.json (optional)
     * @returns {Object} Normalized search term and display info with properties:
     *                   {searchTerm, type, display, nativeName?, defaultName?}
     */
    function parseObjectId(id, cultureData) {
        if (typeof id !== 'string') {
            return { searchTerm: String(id), type: 'other', display: String(id) };
        }
        
        // Handle NAME prefix (solar system objects)
        if (id.startsWith('NAME ')) {
            var defaultName = SOLAR_SYSTEM_DEFAULT_NAMES[id] || id.substring(5).trim();
            var searchTerm = defaultName;
            var nativeName = null;
            
            if (cultureData && cultureData.common_names && cultureData.common_names[id]) {
                var entries = cultureData.common_names[id];
                if (Array.isArray(entries) && entries.length > 0) {
                    nativeName = entries[0].native || null;
                }
            }
            
            return { 
                searchTerm: searchTerm,
                type: 'solar', 
                display: id,
                nativeName: nativeName,
                defaultName: defaultName
            };
        }
        
        // Handle HIP prefix
        if (id.startsWith('HIP ')) {
            var hipNum = id.substring(4).trim();
            var searchTerm = 'HIP ' + hipNum;
            var nativeName = null;
            
            if (cultureData && cultureData.common_names && cultureData.common_names[id]) {
                var entries = cultureData.common_names[id];
                if (Array.isArray(entries) && entries.length > 0) {
                    nativeName = entries[0].native || null;
                }
            }
            
            return { searchTerm: searchTerm, type: 'hip', display: id, nativeName: nativeName };
        }
        
        // Handle Messier objects
        if (id.startsWith('M ')) return { searchTerm: id, type: 'messier', display: id };
        
        // Handle NGC objects (with and without space)
        if (id.startsWith('NGC ')) return { searchTerm: id, type: 'ngc', display: id };
        if (id.startsWith('NGC') && /^NGC\d+/.test(id)) {
            var num = id.substring(3);
            return { searchTerm: 'NGC ' + num, type: 'ngc', display: id };
        }
        
        // Handle IC objects (with and without space)
        if (id.startsWith('IC ')) return { searchTerm: id, type: 'ic', display: id };
        if (id.startsWith('IC') && /^IC\d+/.test(id)) {
            var num = id.substring(2);
            return { searchTerm: 'IC ' + num, type: 'ic', display: id };
        }
        
        // Handle DSO prefix
        if (id.startsWith('DSO:')) {
            var dsoId = id.substring(4);
            return { searchTerm: dsoId, type: 'dso', display: dsoId };
        }
        
        // Handle bare numbers (interpret as HIP IDs)
        if (/^\d+$/.test(id)) {
            var searchTerm = 'HIP ' + id;
            var nativeName = null;
            var hipKey = 'HIP ' + id;
            
            if (cultureData && cultureData.common_names && cultureData.common_names[hipKey]) {
                var entries = cultureData.common_names[hipKey];
                if (Array.isArray(entries) && entries.length > 0) {
                    nativeName = entries[0].native || null;
                }
            }
            
            return { searchTerm: searchTerm, type: 'hip', display: hipKey, nativeName: nativeName };
        }
        
        return { searchTerm: id, type: 'other', display: id };
    }

    /**
     * Universal object navigation function.
     * Handles navigation to any celestial object by its ID or name.
     * 
     * Features:
     * - Intelligent ID parsing for various catalog formats
     * - Special handling for solar system objects (direct focus bypasses search)
     * - Two-step search-then-focus for reliable targeting of stars/DSOs
     * - Smooth FOV transition after centering
     * - Emits objectSelected event for UI synchronization
     * - Displays user-friendly notifications with native names when available
     * 
     * @param {string} objectId - Object ID (HIP, M, NGC, NAME, etc.) or name
     * @param {number} zoomFov - Zoom level in degrees (default: 15°)
     * @param {string} objectType - Type of object (star, constellation, etc.)
     * @param {Object} cultureData - Culture data from index.json for native name lookup
     * @param {function} callback - Optional callback after navigation, receives (success, actualName)
     */
    function goToObject(objectId, zoomFov, objectType, cultureData, callback) {
        // Handle optional parameters with flexible argument order
        if (typeof zoomFov === 'function') {
            callback = zoomFov;
            zoomFov = 15;
            objectType = 'object';
            cultureData = null;
        } else if (typeof objectType === 'function') {
            callback = objectType;
            objectType = 'object';
            cultureData = null;
        } else if (typeof cultureData === 'function') {
            callback = cultureData;
            cultureData = null;
        }
        
        zoomFov = zoomFov || 15;
        objectType = objectType || 'object';
        
        // Parse the ID to get proper search term
        var parsed = parseObjectId(objectId, cultureData);
        var searchTerm = parsed.searchTerm;
        
        console.log("[StelUtils] Navigating to object:", objectId, "-> parsed:", parsed);
        
        // Clear any existing selection
        clearSelection();
        
        // ===== SPECIAL HANDLING FOR SOLAR SYSTEM OBJECTS =====
        // For solar system objects (NAME Sun, NAME Jupiter, etc.), 
        // use direct focus with the default English name.
        // This bypasses the /api/objects/find search which may return 
        // moons instead of planets (e.g., "Jupiter" search returns Galilean moons).
        if (parsed.type === 'solar') {
            var directName = parsed.defaultName || searchTerm;
            console.log("[StelUtils] Solar system object, using direct focus:", directName);
            
            rc.postCmd("/api/main/focus", { target: directName, mode: "center" }, null, function() {
                setTimeout(function() {
                    setFov(zoomFov, 2);
                    var displayName = parsed.nativeName || directName;
                    showNotification(rc.tr("Centering on: ") + displayName);
                    emitObjectSelected(directName, objectId, objectType);
                    if (callback) callback(true, directName);
                }, 300);
            });
            return;
        }
        
        // ===== NORMAL SEARCH FOR OTHER OBJECTS =====
        // Step 1: Search to get the correct object name (resolves aliases)
        $.ajax({
            url: "/api/objects/find",
            data: { str: searchTerm },
            dataType: "json",
            success: function(data) {
                if (data && data.length > 0) {
                    var correctName = data[0];
                    console.log("[StelUtils] Selected object:", correctName);
                    
                    // Step 2: Focus on the correct name
                    rc.postCmd("/api/main/focus", { target: correctName, mode: "center" }, null, function() {
                        setTimeout(function() {
                            setFov(zoomFov, 2);
                            var displayName = parsed.nativeName || correctName;
                            showNotification(rc.tr("Centering on: ") + displayName);
                            emitObjectSelected(correctName, objectId, objectType);
                            if (callback) callback(true, correctName);
                        }, 300);
                    });
                } else {
                    // Try direct focus without search (for objects like Sun, Moon, planets)
                    console.log("[StelUtils] Search failed, trying direct focus:", searchTerm);
                    
                    rc.postCmd("/api/main/focus", { target: searchTerm, mode: "center" }, null, function() {
                        setTimeout(function() {
                            setFov(zoomFov, 2);
                            var displayName = parsed.nativeName || searchTerm;
                            showNotification(rc.tr("Centering on: ") + displayName);
                            emitObjectSelected(searchTerm, objectId, objectType);
                            if (callback) callback(true, searchTerm);
                        }, 300);
                    });
                }
            },
            error: function(xhr, status, errorThrown) {
                console.error("[StelUtils] Error searching for object:", errorThrown);
                
                // Try direct focus as fallback
                rc.postCmd("/api/main/focus", { target: searchTerm, mode: "center" }, null, function() {
                    setTimeout(function() {
                        setFov(zoomFov, 2);
                        var displayName = parsed.nativeName || searchTerm;
                        showNotification(rc.tr("Centering on: ") + displayName);
                        emitObjectSelected(searchTerm, objectId, objectType);
                        if (callback) callback(true, searchTerm);
                    }, 300);
                });
            }
        });
    }

		/**
		 * Navigate to a star by its HIP ID or name.
		 * Convenience wrapper around goToObject with star-specific defaults.
		 * 
		 * @param {string} starId - HIP ID or star name
		 * @param {number} zoomFov - Zoom level (default: 15°)
		 * @param {Object} cultureData - Culture data for native name lookup
		 * @param {function} callback - Optional callback after navigation
		 */
		function goToStar(starId, zoomFov, cultureData, callback) {
				// Handle optional parameters with flexible argument order
				if (typeof zoomFov === 'function') {
						callback = zoomFov;
						zoomFov = 15;
						cultureData = null;
				} else if (typeof cultureData === 'function') {
						callback = cultureData;
						cultureData = null;
				}
				
				// Ensure zoomFov has a valid value
				zoomFov = zoomFov || 15;
				
				console.log("[StelUtils] goToStar called with:", {
						starId: starId,
						zoomFov: zoomFov,
						hasCultureData: !!cultureData
				});
				
				goToObject(starId, zoomFov, 'star', cultureData, callback);
		}

		/**
		 * Navigate to a zodiac sign by focusing on its ecliptic longitude.
		 * 
		 * Zodiac signs are NOT constellations — they are equal divisions of the
		 * ecliptic. Using the `target` parameter would incorrectly match the
		 * same-named constellation, so we compute the J2000 position of the
		 * sign's midpoint and pass it via `position` instead.
		 * 
		 * IMPORTANT: `position` must be sent as a NAMED parameter whose value
		 * is a JSON array of 3 doubles. The correct form-urlencoded body is:
		 * 
		 *     position=[x,y,z]
		 * 
		 * Sending a bare array or a JSON object `{position:[...]}` will be
		 * silently ignored by the server, and the legacy target-based lookup
		 * will run instead — which is exactly the bug we are fixing.
		 * 
		 * @param {string} signName        - Display name (for logging/events)
		 * @param {string} signId          - Composite ID
		 * @param {number} zodiacLongitude - Ecliptic longitude in degrees (0–360)
		 * @param {number} [zoomFov]       - Optional FOV to zoom to after focus
		 * @returns {Promise}
		 */
		function goToZodiacSign(signName, signId, zodiacLongitude, zoomFov) {
				// -----------------------------------------------------------------
				// Guard: if longitude is missing, fall back to legacy behavior.
				// (This should not happen for cultures that define `zodiac`.)
				// -----------------------------------------------------------------
				if (typeof zodiacLongitude !== 'number' || isNaN(zodiacLongitude)) {
						console.warn('[stellarium-utils] goToZodiacSign: missing zodiacLongitude, falling back to target');
						return goToObject(signName, zoomFov, 'zodiac');
				}

				// -----------------------------------------------------------------
				// Compute the J2000 unit vector for the sign's midpoint.
				// -----------------------------------------------------------------
				var position = eclipticToJ2000Vector(zodiacLongitude, 0);

				// -----------------------------------------------------------------
				// Send `position` as a NAMED parameter (form-urlencoded).
				// The server expects the value to be a JSON array of 3 doubles.
				// -----------------------------------------------------------------
				var focusPromise = $.ajax({
						url: '/api/main/focus',
						method: 'POST',
						data: {
								position: JSON.stringify(position)   // e.g. "position=[0.933,0.357,0.035]"
						}
						// Default contentType is application/x-www-form-urlencoded — correct.
				});

				// -----------------------------------------------------------------
				// Optionally zoom to the requested FOV after focusing.
				// `mode` has no effect when `position` is used, so we set FOV
				// explicitly via /api/main/fov.
				// -----------------------------------------------------------------
				if (typeof zoomFov === 'number' && zoomFov > 0) {
						focusPromise = focusPromise.then(function() {
								return $.ajax({
										url: '/api/main/fov',
										method: 'POST',
										data: { fov: zoomFov }
								});
						});
				}

				// -----------------------------------------------------------------
				// Emit event for UI sync (same contract as other goTo* functions).
				// -----------------------------------------------------------------
				return focusPromise.then(function() {
						$(document).trigger('objectSelected', {
								name: signName,
								id:   signId,
								type: 'zodiac'
						});
				}).catch(function(err) {
						console.error('[stellarium-utils] goToZodiacSign failed:', err);
				});
		}

		/**
		 * Convert ecliptic coordinates (λ, β) to a J2000 unit vector.
		 * 
		 * Uses the obliquity of the ecliptic at J2000 (ε ≈ 23.4392911°).
		 * The result is a unit vector, suitable for the `position` parameter
		 * of /api/main/focus.
		 * 
		 * @param {number} lambdaDeg - Ecliptic longitude in degrees (0–360)
		 * @param {number} betaDeg   - Ecliptic latitude in degrees (default 0)
		 * @returns {Array<number>} [x, y, z] unit vector in J2000 frame
		 */
		function eclipticToJ2000Vector(lambdaDeg, betaDeg) {
				var lambda = lambdaDeg * Math.PI / 180;
				var beta   = (betaDeg || 0) * Math.PI / 180;
				var eps    = 23.4392911 * Math.PI / 180;   // obliquity of the ecliptic (J2000)

				// Spherical (ecliptic) → Cartesian (ecliptic)
				var xEcl = Math.cos(beta) * Math.cos(lambda);
				var yEcl = Math.cos(beta) * Math.sin(lambda);
				var zEcl = Math.sin(beta);

				// Rotate around X axis by +eps to get equatorial J2000
				var x = xEcl;
				var y = yEcl * Math.cos(eps) - zEcl * Math.sin(eps);
				var z = yEcl * Math.sin(eps) + zEcl * Math.cos(eps);

				// Normalize (defensive: should already be unit length)
				var len = Math.sqrt(x * x + y * y + z * z);
				if (len > 0 && Math.abs(len - 1) > 1e-9) {
						x /= len;
						y /= len;
						z /= len;
				}

				return [x, y, z];
		}

		/**
		 * Navigates to an asterism with customizable FOV.
		 * 
		 * Clears any existing selection first.
		 * Emits objectSelected event for bidirectional sync.
		 * 
		 * @param {string} asterismName - Name of the asterism
		 * @param {string} asterismId - Unique identifier for the asterism (optional)
		 * @param {number} zoomFov - Zoom FOV (optional, default: 30)
		 * @param {function} callback - Optional callback
		 */
		function goToAsterism(asterismName, asterismId, zoomFov, callback) {
				// Handle optional parameters
				if (typeof asterismId === 'function') {
						callback = asterismId;
						asterismId = null;
						zoomFov = 30;
				} else if (typeof zoomFov === 'function') {
						callback = zoomFov;
						zoomFov = 30;
				} else if (typeof asterismId === 'number') {
						zoomFov = asterismId;
						asterismId = null;
				}
				
				zoomFov = zoomFov || 30;
				
				console.log("[StelUtils] goToAsterism called with:", {
						asterismName: asterismName,
						asterismId: asterismId,
						zoomFov: zoomFov
				});
				
				clearSelection();
				setTimeout(function() {
						centerAndZoom(asterismName, zoomFov, 2, asterismId || asterismName, "asterism", callback);
						showNotification(rc.tr("Centering on asterism: ") + asterismName + " (FOV: " + zoomFov + "°)");
				}, 50);
		}

		/**
		 * Navigates to a lunar mansion with customizable FOV.
		 * 
		 * CRITICAL: This function now accepts an optional mansionId parameter
		 * which is used for the objectSelected event. This enables proper
		 * synchronization with both button and table interfaces.
		 * 
		 * The mansionId can be:
		 * - Composite ID like "lunar_16" (from skyculture.js buttons)
		 * - undefined (when called with name only)
		 * - Any other identifier that should be passed through the event
		 * 
		 * Flow:
		 * 1. Clear any existing selection
		 * 2. Center view on the mansion by its English name
		 * 3. Zoom to optimal FOV (customizable from UI, default: 30 degrees)
		 * 4. Emit objectSelected event with the provided mansionId
		 * 5. Both button and table UIs update based on this event
		 * 
		 * @param {string} mansionName - Name of the lunar mansion (English name preferred)
		 * @param {string} mansionId - Unique identifier (composite ID like "lunar_16") - OPTIONAL
		 * @param {number} zoomFov - Zoom FOV (optional, default: 30)
		 * @param {function} callback - Optional callback after navigation
		 */
		function goToLunarMansion(mansionName, mansionId, zoomFov, callback) {
				// Handle optional parameters
				if (typeof mansionId === 'function') {
						callback = mansionId;
						mansionId = null;
						zoomFov = 30;
				} else if (typeof zoomFov === 'function') {
						callback = zoomFov;
						zoomFov = 30;
				} else if (typeof mansionId === 'number') {
						zoomFov = mansionId;
						mansionId = null;
				}
				
				zoomFov = zoomFov || 30;
				
				console.log("[StelUtils] goToLunarMansion called with:", {
						mansionName: mansionName,
						mansionId: mansionId,
						zoomFov: zoomFov
				});
				
				// Clear any existing selection to prevent view conflicts
				clearSelection();
				
				setTimeout(function() {
						// Center and zoom to the lunar mansion
						// Use mansionName for navigation, mansionId for the emitted event
						centerAndZoom(mansionName, zoomFov, 2, mansionId || mansionName, "lunar", callback);
						
						// Show notification to user
						showNotification(rc.tr("Center on lunar mansion: ") + mansionName + " (FOV: " + zoomFov + "°)");
				}, 50);
		}

    // =====================================================================
    // CONSTELLATION DISPLAY STATE MANAGEMENT
    // =====================================================================

    /**
     * Saves the current constellation display settings.
     * Called before isolating a constellation to enable restoration later.
     */
    function saveConstellationDisplayStates() {
        savedConstellationStates.linesDisplayed = propApi.getStelProp("ConstellationMgr.linesDisplayed");
        savedConstellationStates.boundariesDisplayed = propApi.getStelProp("ConstellationMgr.boundariesDisplayed");
        savedConstellationStates.labelsDisplayed = propApi.getStelProp("ConstellationMgr.namesDisplayed");
        savedConstellationStates.artDisplayed = propApi.getStelProp("ConstellationMgr.artDisplayed");
        savedConstellationStates.fov = getCurrentFov();
        hasSavedState = true;
        console.log("[StelUtils] Saved constellation states");
    }

    /**
     * Restores the previous constellation display settings.
     * Called after isolation is cleared.
     */
    function restoreConstellationDisplayStates() {
        if (!hasSavedState) return;
        
        var currentLines = propApi.getStelProp("ConstellationMgr.linesDisplayed");
        if (currentLines !== savedConstellationStates.linesDisplayed) {
            if (savedConstellationStates.linesDisplayed) {
                actions.execute("actionShow_Constellation_Lines");
            } else if (currentLines === true) {
                actions.execute("actionShow_Constellation_Lines");
            }
        }
        
        var currentBoundaries = propApi.getStelProp("ConstellationMgr.boundariesDisplayed");
        if (currentBoundaries !== savedConstellationStates.boundariesDisplayed) {
            if (savedConstellationStates.boundariesDisplayed) {
                actions.execute("actionShow_Constellation_Boundaries");
            } else if (currentBoundaries === true) {
                actions.execute("actionShow_Constellation_Boundaries");
            }
        }
        
        var currentLabels = propApi.getStelProp("ConstellationMgr.namesDisplayed");
        if (currentLabels !== savedConstellationStates.labelsDisplayed) {
            if (savedConstellationStates.labelsDisplayed) {
                actions.execute("actionShow_Constellation_Labels");
            } else if (currentLabels === true) {
                actions.execute("actionShow_Constellation_Labels");
            }
        }
        
        var currentArt = propApi.getStelProp("ConstellationMgr.artDisplayed");
        if (currentArt !== savedConstellationStates.artDisplayed) {
            if (savedConstellationStates.artDisplayed) {
                actions.execute("actionShow_Constellation_Art");
            } else if (currentArt === true) {
                actions.execute("actionShow_Constellation_Art");
            }
        }
        
        if (savedConstellationStates.fov !== null && savedConstellationStates.fov !== getCurrentFov()) {
            setFov(savedConstellationStates.fov, 2);
        }
        
        hasSavedState = false;
        console.log("[StelUtils] Restored constellation states");
    }

    /**
     * Enables all constellation display elements.
     * Called before isolating a constellation to ensure visibility.
     */
    function enableAllConstellationDisplays() {
        if (propApi.getStelProp("ConstellationMgr.linesDisplayed") === false) {
            actions.execute("actionShow_Constellation_Lines");
        }
        if (propApi.getStelProp("ConstellationMgr.boundariesDisplayed") === false) {
            actions.execute("actionShow_Constellation_Boundaries");
        }
        if (propApi.getStelProp("ConstellationMgr.namesDisplayed") === false) {
            actions.execute("actionShow_Constellation_Labels");
        }
        if (propApi.getStelProp("ConstellationMgr.artDisplayed") === false) {
            actions.execute("actionShow_Constellation_Art");
        }
    }

    // =====================================================================
    // CONSTELLATION HIGHLIGHT/ISOLATION (Core Logic)
    // =====================================================================

		/**
		 * Toggles constellation highlighting/isolation with customizable FOV.
		 * 
		 * First press: clears any existing selection, saves current state,
		 *              enables all constellation displays, isolates and centers
		 *              on the constellation with 60° FOV.
		 * Second press: restores previous state and clears isolation.
		 * 
		 * If "Highlight without Isolation" is checked, only centers on the constellation
		 * without changing isolation settings.
		 *
		 * @param {string} constellationName - Name of the constellation
		 * @param {string} constellationId - Optional ID of the constellation (from index.json)
		 * @param {number} zoomFov - Zoom FOV (optional, default: 60)
		 * @returns {boolean} True if constellation was highlighted, false if cleared
		 */
		function toggleConstellationHighlight(constellationName, constellationId, zoomFov) {
				var searchTerm = constellationName.replace(/_/g, ' ');
				searchTerm = searchTerm.replace(/\b\w/g, function(l) { return l.toUpperCase(); });
				zoomFov = zoomFov || 60;
				var isCurrentlyHighlighted = (currentIsolatedConstellation === searchTerm);
				
				// ============================================================
				// NEW: Check if user wants navigation without isolation
				// ============================================================
				var noIsolation = $('#highlight-no-isolation').is(':checked');
				
				if (isCurrentlyHighlighted) {
						console.log("[StelUtils] Toggle OFF - Clearing highlight:", searchTerm);
						
						propApi.setStelProp("ConstellationMgr.isolateSelected", false);
						propApi.setStelProp("ConstellationMgr.flagConstellationPick", false);
						clearSelection();
						restoreConstellationDisplayStates();
						currentIsolatedConstellation = null;
						
						showNotification(rc.tr("Cleared highlight: ") + searchTerm);
						emitObjectSelected("", "", "none");
						return false;
				} else {
						console.log("[StelUtils] Toggle ON - Isolating constellation:", searchTerm);
						console.log("[StelUtils] Zoom FOV value:", zoomFov);
						
						clearSelection();
						
						// ============================================================
						// Only save and enable displays if we're actually isolating
						// ============================================================
						if (!noIsolation) {
								if (!hasSavedState) {
										saveConstellationDisplayStates();
								}
								enableAllConstellationDisplays();
						}
						
						setTimeout(function() {
								// ============================================================
								// Only set isolation properties if not in "no isolation" mode
								// ============================================================
								if (!noIsolation) {
										propApi.setStelProp("ConstellationMgr.flagConstellationPick", true);
										propApi.setStelProp("ConstellationMgr.isolateSelected", true);
								}
								
								rc.postCmd("/api/main/focus", { target: searchTerm, mode: "zoom" }, null, function() {});
								currentIsolatedConstellation = searchTerm;
								
								setTimeout(function() {
										rc.postCmd("/api/scripts/direct", {
												code: "core.moveToObject(\"" + searchTerm + "\", 2); StelMovementMgr.zoomTo(" + zoomFov + ", 2);",
												useIncludes: false
										});
										var emitId = constellationId || searchTerm;
										emitObjectSelected(searchTerm, emitId, "constellation");
										
										// Show appropriate notification
										var message = noIsolation ? 
												rc.tr("Navigating to constellation: ") + searchTerm :
												rc.tr("Isolating constellation: ") + searchTerm + " (FOV: " + zoomFov + "°)";
										showNotification(message);
								}, 150);
						}, 100);
						return true;
				}
		}

    /**
     * Clears all constellation highlighting and restores previous state.
     * Emits event to clear button states.
     */
    function clearConstellationHighlight() {
        console.log("[StelUtils] Clearing all constellation highlights");
        
        propApi.setStelProp("ConstellationMgr.isolateSelected", false);
        propApi.setStelProp("ConstellationMgr.flagConstellationPick", false);
        clearSelection();
        restoreConstellationDisplayStates();
        currentIsolatedConstellation = null;
        
        emitObjectSelected("", "", "none");
        showNotification(rc.tr("All constellations visible"));
    }

    /**
     * Gets the currently highlighted constellation name.
     * 
     * @returns {string|null} Name of highlighted constellation or null
     */
    function getHighlightedConstellation() {
        return currentIsolatedConstellation;
    }

    /**
     * Checks if a specific constellation is currently highlighted.
     * 
     * @param {string} constellationName - Name to check
     * @returns {boolean} True if highlighted
     */
    function isConstellationHighlighted(constellationName) {
        var searchTerm = constellationName.replace(/_/g, ' ');
        searchTerm = searchTerm.replace(/\b\w/g, function(l) { return l.toUpperCase(); });
        return currentIsolatedConstellation === searchTerm;
    }

		// ========================================================================
		// DESCRIPTION DIRECTION TOGGLE
		// ========================================================================

		/**
		 * Toggle text direction of description iframes.
		 * Simple implementation - toggles between LTR and RTL.
		 */
		function toggleDescriptionDirection() {
				// Get current direction from localStorage or default to 'ltr'
				var currentDirection = localStorage.getItem('descriptionDirection') || 'ltr';
				var newDirection = (currentDirection === 'ltr') ? 'rtl' : 'ltr';
				
				// Save to localStorage
				localStorage.setItem('descriptionDirection', newDirection);
				
				// Update all description iframes
				var iframeSelectors = [
						'#vo_skycultureinfo',
						'#stats-vo-skycultureinfo',
						'#scriptinfo',
						'#vo_projectioninfo',
						'#vo_landscapeinfo',
						'#s3d_info'
				];
				
				for (var i = 0; i < iframeSelectors.length; i++) {
						var $iframe = $(iframeSelectors[i]);
						if (!$iframe || !$iframe.length) continue;
						
						// Store direction on iframe
						$iframe.data('direction', newDirection);
						
						// Apply direction to iframe content
						applyDirectionToIframe($iframe, newDirection);
				}
				
				// Update button text
				var $btn = $('#btn-toggle-description-direction');
				if ($btn.length) {
						var nextText = (newDirection === 'ltr') ? 'RTL' : 'LTR';
						$btn.html('↔ ' + rc.tr("Switch to") + ' ' + nextText);
				}
				
				// Update status badge
				var $status = $('#description-direction-status');
				if ($status.length) {
						$status.text(newDirection.toUpperCase());
						$status.removeClass('ltr rtl').addClass(newDirection);
				}
		}

		/**
		 * Apply direction to an iframe.
		 * 
		 * @param {jQuery} $iframe - The iframe element
		 * @param {string} direction - 'ltr' or 'rtl'
		 */
		function applyDirectionToIframe($iframe, direction) {
				if (!$iframe || !$iframe.length) return;
				
				try {
						var iframeDoc = $iframe[0].contentDocument || $iframe[0].contentWindow.document;
						if (!iframeDoc) return;
						
						// Simple: just set the direction on html and body
						var styleId = 'dir-style';
						var styleEl = iframeDoc.getElementById(styleId);
						
						if (!styleEl) {
								styleEl = iframeDoc.createElement('style');
								styleEl.id = styleId;
								if (iframeDoc.head) iframeDoc.head.appendChild(styleEl);
								else iframeDoc.body.appendChild(styleEl);
						}
						
						if (direction === 'rtl') {
								styleEl.textContent = 'html, body { direction: rtl !important; text-align: right !important; }';
						} else {
								styleEl.textContent = 'html, body { direction: ltr !important; text-align: left !important; }';
						}
						
				} catch (e) {
						// Cross-origin: reload with parameter
						var src = $iframe.attr('src') || '';
						var baseUrl = src.split('?')[0] || '';
						var newSrc = baseUrl + (direction === 'rtl' ? '?dir=rtl' : '');
						if (newSrc !== src) $iframe.attr('src', newSrc);
				}
		}

		/**
		 * Initialize description direction from saved preference.
		 */
		function initDescriptionDirection() {
				var savedDirection = localStorage.getItem('descriptionDirection') || 'ltr';
				
				// Update all iframes
				var iframeSelectors = [
						'#vo_skycultureinfo',
						'#stats-vo-skycultureinfo',
						'#scriptinfo',
						'#vo_projectioninfo',
						'#vo_landscapeinfo',
						'#s3d_info'						
				];
				
				for (var i = 0; i < iframeSelectors.length; i++) {
						var $iframe = $(iframeSelectors[i]);
						if (!$iframe || !$iframe.length) continue;
						
						$iframe.data('direction', savedDirection);
						applyDirectionToIframe($iframe, savedDirection);
						
						// Re-apply on iframe load
						$iframe.off('load.direction').on('load.direction', function() {
								var dir = $(this).data('direction') || 'ltr';
								applyDirectionToIframe($(this), dir);
						});
				}
				
				// Update button text
				var $btn = $('#btn-toggle-description-direction');
				if ($btn.length) {
						var nextText = (savedDirection === 'ltr') ? 'RTL' : 'LTR';
						$btn.html('↔ ' + rc.tr("Switch to") + ' ' + nextText);
				}
				
				// Update status badge
				var $status = $('#description-direction-status');
				if ($status.length) {
						$status.text(savedDirection.toUpperCase());
						$status.removeClass('ltr rtl').addClass(savedDirection);
				}
		}

    // =====================================================================
    // INITIALIZATION
    // =====================================================================

    /**
     * Initializes the utilities module.
     */
    function init() {
        console.log("[StelUtils] Initialized shared utilities v3.0.0");
    }

    // =====================================================================
    // PUBLIC API
    // =====================================================================

    var publ = {
        init: init,
        
        // FOV Management
        getCurrentFov: getCurrentFov,
        setFov: setFov,
        resetZoom: resetZoom,
        
        // Object Navigation
        centerOnObject: centerOnObject,
        centerAndZoom: centerAndZoom,
        clearSelection: clearSelection,
        
        // Universal object navigation
        goToObject: goToObject,
        goToStar: goToStar,
        goToZodiacSign: goToZodiacSign,
        goToAsterism: goToAsterism,
        goToLunarMansion: goToLunarMansion,
        parseObjectId: parseObjectId,
        
        // Constellation Display State Management
        saveConstellationDisplayStates: saveConstellationDisplayStates,
        restoreConstellationDisplayStates: restoreConstellationDisplayStates,
        enableAllConstellationDisplays: enableAllConstellationDisplays,
        
        // Constellation Highlight/Isolation
        toggleConstellationHighlight: toggleConstellationHighlight,
        clearConstellationHighlight: clearConstellationHighlight,
        getHighlightedConstellation: getHighlightedConstellation,
        isConstellationHighlighted: isConstellationHighlighted,
        
        // Event emission
        emitObjectSelected: emitObjectSelected,
        
        // Utilities
        showNotification: showNotification,
        
        // Event handling support for other modules
        on: function(event, callback) { $(publ).on(event, callback); },
        off: function(event, callback) { $(publ).off(event, callback); },
				
				// Description Direction Toggle
				toggleDescriptionDirection: toggleDescriptionDirection,
				applyDirectionToIframe: applyDirectionToIframe,
				initDescriptionDirection: initDescriptionDirection
    };

		if (typeof window !== 'undefined') {
				window._stelUtils = publ;
		}

    return publ;
});