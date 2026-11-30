library(sf)
library(arcgislayers)
library(dplyr)
library(httr2)
library(jsonlite)

# PLSS aliquots endpoint
plss_url <- "https://gis.blm.gov/natlplss/rest/services/Cadastral/BLM_Natl_PLSS_CadNSDI/MapServer/3"

# Cache metadata request to prevent repeated requests
plss_session <- arc_open(plss_url)

# Function to download PLSS aliquots from ArcGIS REST API and format as quarters
download_plss_quarters <- function(county) {
    # Create bounding box for county
    county_bbox <- st_bbox(county)
    # Format bbox as JSON for ArcGIS REST API
    bbox_json <- toJSON(list(
        xmin = county_bbox[["xmin"]],
        ymin = county_bbox[["ymin"]],
        xmax = county_bbox[["xmax"]],
        ymax = county_bbox[["ymax"]],
        spatialReference = list(wkid = 5070)
    ), auto_unbox = TRUE)  
    # Request object IDs for bounding box
    object_id_resp <- request(paste0(plss_url, "/query")) |>
    req_body_form(
        where = "1=1",
        geometry = bbox_json,
        geometryType = "esriGeometryEnvelope",
        inSR = "5070",
        spatialRel = "esriSpatialRelIntersects",
        returnIdsOnly = "true",
        f = "json"
    ) |>
    req_retry(max_tries = 4) |>
    req_perform() |>
    resp_body_json()
    # Get object ID vector from response
    object_ids <- unlist(object_id_resp$objectIds)
    if(length(object_ids) == 0) return(NULL)
    # Chunk object IDs into groups of 1500 for ArcGIS REST API
    object_id_chunks <- split(object_ids, ceiling(seq_along(object_ids) / 1500))
    # arc_select() to get aliquots for each chunk of object IDs
    plss_aliquots <- lapply(object_id_chunks, function(ids) {
    arc_select(
        plss_session,
        where  = paste0("OBJECTID IN (", paste(ids, collapse = ","), ")"),
        crs    = 5070,
        fields = c("PLSSID", "FRSTDIVID", "SECDIVTYP", "SECDIVNO", "QSEC"),
        geometryPrecision = 1
        )
    }) |> bind_rows()
    # Return early if no aliquots found for county
    if(nrow(plss_aliquots) == 0) {
        return(plss_aliquots)
    }
    # Format aliquots into quarters
    plss_quarters <- format_quarters(plss_aliquots)
    # Filter out quarters outside of county bounds
    county_quarter_indices <- lengths(st_within(st_point_on_surface(st_geometry(plss_quarters)), county)) > 0
    county_quarters <- plss_quarters[county_quarter_indices, ]
    # Return quarters for county
    return(county_quarters)
}

# Format quarters from PLSS aliquots
format_quarters <- function(aliquots) {
    # Add column for area in hectares
    aliquots$area_ha <- as.numeric(st_area(aliquots)) / 10000
    # Add column for state abbreviations
    aliquots$state <- substr(aliquots$PLSSID, 1, 2)
    # Add quarter code
    quarter_codes <- c("NE", "NW", "SE", "SW")
    aliquots$sec_quarter <- substr(aliquots$SECDIVNO, nchar(aliquots$SECDIVNO) - 1, nchar(aliquots$SECDIVNO))
    aliquots$quarter_code <- case_when(
        aliquots$QSEC %in% quarter_codes ~ aliquots$QSEC,
        (is.na(aliquots$SECDIVTYP) | aliquots$SECDIVTYP %in% c("A", "")) & aliquots$sec_quarter %in% quarter_codes ~ aliquots$sec_quarter,
        aliquots$area_ha >= 120 ~ "UNK",
        TRUE ~ NA_character_
    )
    # Handle sections with missing quarter codes
    missing_quarter_codes <- which(is.na(aliquots$quarter_code))
    if(length(missing_quarter_codes) > 0) {
        sections_missing_quarter_codes <- unique(aliquots$FRSTDIVID[missing_quarter_codes])
        # Get bounding box of sections with missing quarter codes, and calculate their midpoints
        section_midpoints <- lapply(sections_missing_quarter_codes, function(section_id) {
            section_bbox <- st_bbox(aliquots[which(aliquots$FRSTDIVID == section_id), ])
            data.frame(
                FRSTDIVID = section_id,
                sec_cx    = 0.5 * (section_bbox[["xmin"]] + section_bbox[["xmax"]]),
                sec_cy    = 0.5 * (section_bbox[["ymin"]] + section_bbox[["ymax"]])
            )
        }) |> bind_rows()
        # Calculate missing quarter midpoints
        missing_quarter_midpoints <- st_coordinates(st_point_on_surface(st_geometry(aliquots)[missing_quarter_codes]))
        # Get indices of sections with missing quarter codes
        section_indices <- match(aliquots$FRSTDIVID[missing_quarter_codes], section_midpoints$FRSTDIVID)
        # Determine which quarter each missing quarter midpoint maps to
        aliquots$quarter_code[missing_quarter_codes] <- paste0(
            ifelse(missing_quarter_midpoints[,"Y"] >= section_midpoints$sec_cy[section_indices], "N", "S"),
            ifelse(missing_quarter_midpoints[,"X"] >= section_midpoints$sec_cx[section_indices], "E", "W")
        )
    }
    # Validate and summarize aliquots into quarters
    invalid_aliquots <- which(!st_is_valid(aliquots))
    if(length(invalid_aliquots) > 0) {
        aliquots[invalid_aliquots, ] <- st_make_valid(aliquots[invalid_aliquots, ])
    }
    quarters <- aliquots |>
        group_by(state, PLSSID, FRSTDIVID, quarter_code) |>
        summarize( # Note: this will merge component polygons into quarters
            n_parts = n(), # Number of polygons merged into this quarter
            has_govt_lot = any(SECDIVTYP == "L", na.rm = TRUE), # Flag for BLM government lots in this quarter
            .groups = "drop" # Removes grouping metadata
        )
    # Add quarter areas
    quarters$area_ha <- round(as.numeric(st_area(quarters)) / 10000, 3)
    # Remove quarters below 0.05 hectares
    quarters <- quarters[quarters$area_ha >= 0.05, ]
    # Return quarters
    return(quarters)
}

