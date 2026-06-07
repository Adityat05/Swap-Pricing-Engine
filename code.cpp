#include <vector>
#include <stdexcept>
#include <cmath>
#include <memory>
#include <algorithm>
#include <iostream>
#include <fstream>
#include <sstream>
#include <string>
#include <iomanip>
#include <tuple>

// =========================================================
// 1. DATA STRUCTURES & UTILITIES
// =========================================================
struct Point {
    double x;
    double y;
};

struct MarketQuote {
    std::string maturity;
    double cash_rate;
    double swap_rate;
};

struct BespokeSwap {
    double fixed_rate;
    int maturity_days;
    int fixed_freq_days;
    int float_freq_days;
};

struct MarketInput {
    std::vector<MarketQuote> quotes;
    double target_day;
    BespokeSwap new_swap;
};

namespace DateUtils {
    int parseMaturityToDays(const std::string& maturityStr) {
        if (maturityStr.empty()) return 0;
        std::string numberPart = "";
        char unit = ' ';
        for (char c : maturityStr) {
            if (std::isdigit(c)) numberPart += c;
            else if (std::isalpha(c)) { unit = c; break; }
        }
        if (numberPart.empty()) return 0;
        int value = std::stoi(numberPart);
        switch (std::toupper(unit)) {
            case 'D': return value * 1;
            case 'W': return value * 7;
            case 'M': return value * 30;
            case 'Y': return value * 360;
            default: return 0;
        }
    }
}

// =========================================================
// 2. MATH & INTERPOLATION ENGINES (Strategy Pattern)
// =========================================================
class Interpolator {
public:
    virtual ~Interpolator() = default;
    virtual double interpolate(double target_x, const std::vector<Point>& points) const = 0;
};

class LinearInterpolator : public Interpolator {
public:
    double interpolate(double target_x, const std::vector<Point>& points) const override {
        if (points.size() < 2) return 0.0;
        if (target_x <= points.front().x) return points.front().y; 
        if (target_x >= points.back().x) return points.back().y; 

        for (size_t i = 1; i < points.size(); ++i) {
            if (target_x <= points[i].x) {
                double fraction = (target_x - points[i-1].x) / (points[i].x - points[i-1].x);
                return points[i-1].y + fraction * (points[i].y - points[i-1].y); 
            }
        }
        return 0.0;
    }
};

class AveragedQuadraticInterpolator : public Interpolator {
private:
    double evaluateParabola(const Point& p0, const Point& p1, const Point& p2, double t) const {
        double l0 = ((t - p1.x) * (t - p2.x)) / ((p0.x - p1.x) * (p0.x - p2.x));
        double l1 = ((t - p0.x) * (t - p2.x)) / ((p1.x - p0.x) * (p1.x - p2.x));
        double l2 = ((t - p0.x) * (t - p1.x)) / ((p2.x - p0.x) * (p2.x - p1.x));
        return p0.y * l0 + p1.y * l1 + p2.y * l2;
    }
public:
    double interpolate(double target_x, const std::vector<Point>& points) const override {
        size_t n = points.size();
        if (n < 3) return 0.0;
        if (target_x <= points.front().x) return points.front().y; 
        if (target_x >= points.back().x) return points.back().y;

        for (size_t i = 0; i < n - 1; ++i) {
            if (target_x >= points[i].x && target_x <= points[i+1].x) {
                if (i == 0) {
                    double fraction = (target_x - points[0].x) / (points[1].x - points[0].x);
                    return points[0].y + fraction * (points[1].y - points[0].y);
                }
                if (i == n - 2) return evaluateParabola(points[i-1], points[i], points[i+1], target_x);

                double q_left = evaluateParabola(points[i-1], points[i], points[i+1], target_x);
                double q_right = evaluateParabola(points[i], points[i+1], points[i+2], target_x);

                double range = points[i+1].x - points[i].x;
                double w_left = (points[i+1].x - target_x) / range;
                double w_right = (target_x - points[i].x) / range;
                return (w_left * q_left) + (w_right * q_right);
            }
        }
        return 0.0; 
    }
};

// =========================================================
// 3. Q3 GENERIC SYSTEM ARCHITECTURE
// =========================================================
class DiscountCurve {
private:
    std::vector<Point> curve_points;
    std::unique_ptr<Interpolator> interpolator;
public:
    DiscountCurve(std::unique_ptr<Interpolator> interp_method) 
        : interpolator(std::move(interp_method)) {
        curve_points.push_back({0.0, 0.0});
    }
    void addPoint(double day, double ln_df) {
        curve_points.push_back({day, ln_df});
        std::sort(curve_points.begin(), curve_points.end(), [](const Point& a, const Point& b) { return a.x < b.x; });
    }
    double getDiscountFactor(double target_day) const {
        if (curve_points.empty()) return 1.0;
        return std::exp(interpolator->interpolate(target_day, curve_points));
    }
};

// Generic Instrument Interface (Fulfills Q3 Architecture Requirement)
class Instrument {
public:
    virtual ~Instrument() = default;
    virtual double calculatePV(const DiscountCurve& curve) const = 0;
};

// =========================================================
// 4. FINANCIAL PRICING ENGINES
// =========================================================
class SwapBootstrapper {
public:
    static double calculateSwapNPV(const DiscountCurve& curve, double target_days, double swap_rate, double guessed_df) {
        double pv_fixed = 0.0;
        for (double day = 180; day <= target_days; day += 180) {
            double df = (day < target_days) ? curve.getDiscountFactor(day) : guessed_df;
            pv_fixed += swap_rate * (180.0 / 360.0) * df;
        }
        return (1.0 - guessed_df) - pv_fixed; 
    }

    static double solveForDiscountFactor(const DiscountCurve& curve, double target_days, double swap_rate) {
        double low = 0.00001, high = 1.0, mid = 0.0;
        for (int i = 0; i < 1000; ++i) {
            mid = (low + high) / 2.0;
            double npv = calculateSwapNPV(curve, target_days, swap_rate, mid);
            if (std::abs(npv) < 1e-9) return mid;
            if (npv > 0) low = mid; else high = mid; 
        }
        throw std::runtime_error("Bisection failed");
    }
};

class SwapPricer {
public:
    static double calculateParSwapRate(const DiscountCurve& curve, double maturity, double fix_freq, double flt_freq) {
        double pv_01 = 0.0; 
        for (double day = fix_freq; day <= maturity; day += fix_freq) {
            pv_01 += (fix_freq / 360.0) * curve.getDiscountFactor(day);
        }
        
        double pv_float = 0.0, prev_df = 1.0;
        for (double day = flt_freq; day <= maturity; day += flt_freq) {
            double df = curve.getDiscountFactor(day);
            pv_float += (prev_df - df);
            prev_df = df;
        }
        return pv_float / pv_01;
    }

    static double calculateSwapPV(const DiscountCurve& curve, double maturity, double rate, double fix_freq, double flt_freq, double notional) {
        double pv_fixed = 0.0;
        for (double day = fix_freq; day <= maturity; day += fix_freq) {
            pv_fixed += notional * rate * (fix_freq / 360.0) * curve.getDiscountFactor(day);
        }
        
        double pv_float = 0.0, prev_df = 1.0;
        for (double day = flt_freq; day <= maturity; day += flt_freq) {
            double df = curve.getDiscountFactor(day);
            pv_float += notional * (prev_df - df);
            prev_df = df;
        }
        return pv_float - pv_fixed;
    }
};

class RiskCalculator {
public:
    static std::vector<double> getWeights(double target_x, const std::vector<Point>& points, bool is_linear) {
        size_t n = points.size();
        std::vector<double> weights(n, 0.0);
        if (n < 2) return weights;
        if (target_x <= points.front().x) { weights[0] = 1.0; return weights; }
        if (target_x >= points.back().x) { weights.back() = 1.0; return weights; }

        if (is_linear) {
            for (size_t i = 1; i < n; ++i) {
                if (target_x <= points[i].x) {
                    double w_R = (target_x - points[i-1].x) / (points[i].x - points[i-1].x);
                    weights[i-1] = 1.0 - w_R;
                    weights[i] = w_R;
                    return weights;
                }
            }
        } else {
            auto getLagrange = [](double x0, double x1, double x2, double t) {
                double l0 = ((t - x1) * (t - x2)) / ((x0 - x1) * (x0 - x2));
                double l1 = ((t - x0) * (t - x2)) / ((x1 - x0) * (x1 - x2));
                double l2 = ((t - x0) * (t - x1)) / ((x2 - x0) * (x2 - x1));
                return std::make_tuple(l0, l1, l2);
            };

            for (size_t i = 0; i < n - 1; ++i) {
                if (target_x >= points[i].x && target_x <= points[i+1].x) {
                    if (i == 0) {
                        double w_R = (target_x - points[0].x) / (points[1].x - points[0].x);
                        weights[0] = 1.0 - w_R; weights[1] = w_R;
                        return weights;
                    }
                    if (i == n - 2) {
                        auto [l0, l1, l2] = getLagrange(points[i-1].x, points[i].x, points[i+1].x, target_x);
                        weights[i-1] += l0; weights[i] += l1; weights[i+1] += l2;
                        return weights;
                    }

                    auto [l0_L, l1_L, l2_L] = getLagrange(points[i-1].x, points[i].x, points[i+1].x, target_x);
                    auto [l0_R, l1_R, l2_R] = getLagrange(points[i].x, points[i+1].x, points[i+2].x, target_x);

                    double range = points[i+1].x - points[i].x;
                    double w_left = (points[i+1].x - target_x) / range;
                    double w_right = (target_x - points[i].x) / range;

                    weights[i-1] += w_left * l0_L;
                    weights[i]   += w_left * l1_L + w_right * l0_R;
                    weights[i+1] += w_left * l2_L + w_right * l1_R;
                    weights[i+2] += w_right * l2_R;
                    return weights;
                }
            }
        }
        return weights;
    }

    static std::vector<double> getPVSensitivities(const DiscountCurve& curve, const std::vector<Point>& points, double maturity, double fixed_rate, double fix_freq, double flt_freq, double notional, bool is_linear) {
        size_t N = points.size();
        std::vector<double> dV_dy(N, 0.0);

        for (double day = fix_freq; day <= maturity; day += fix_freq) {
            std::vector<double> w = getWeights(day, points, is_linear);
            double df = curve.getDiscountFactor(day);
            double cf = notional * fixed_rate * (fix_freq / 360.0);
            for(size_t i=0; i<N; ++i) dV_dy[i] -= cf * df * w[i];
        }

        double prev_day = 0.0;
        for (double day = flt_freq; day <= maturity; day += flt_freq) {
            std::vector<double> w_prev = getWeights(prev_day, points, is_linear);
            std::vector<double> w_curr = getWeights(day, points, is_linear);
            double df_prev = curve.getDiscountFactor(prev_day);
            double df_curr = curve.getDiscountFactor(day);
            for(size_t i=0; i<N; ++i) dV_dy[i] += notional * (df_prev * w_prev[i] - df_curr * w_curr[i]);
            prev_day = day;
        }
        return dV_dy;
    }

    static std::vector<double> calcCashRisks(const DiscountCurve& curve, const std::vector<Point>& points, double maturity, double fixed_rate, double fix_freq, double flt_freq, double notional, bool is_linear) {
        std::vector<double> dV_dy = getPVSensitivities(curve, points, maturity, fixed_rate, fix_freq, flt_freq, notional, is_linear);
        std::vector<double> risks(points.size() - 1, 0.0);
        for(size_t j = 1; j < points.size(); ++j) {
            risks[j-1] = dV_dy[j] * (- (points[j].x / 360.0) * std::exp(points[j].y));
        }
        return risks;
    }

    static std::vector<double> calcSwapRisks(const DiscountCurve& curve, const std::vector<Point>& points, double maturity, double fixed_rate, double fix_freq, double flt_freq, double notional, bool is_linear) {
        std::vector<double> dV_dy = getPVSensitivities(curve, points, maturity, fixed_rate, fix_freq, flt_freq, notional, is_linear);
        size_t N = points.size();
        std::vector<std::vector<double>> J(N, std::vector<double>(N, 0.0));

        for (size_t i = 1; i < N; ++i) {
            double t_i = points[i].x, df_i = std::exp(points[i].y);
            if (t_i <= 180) {
                J[i][i] = -(t_i / 360.0) * df_i; 
            } else {
                double dt_i = t_i / 360.0, pv_past = 0.0;
                std::vector<double> dPV_dp(N, 0.0);

                for (double day = 180; day < t_i; day += 180) {
                    std::vector<Point> tmp(points.begin(), points.begin() + i);
                    std::vector<double> w = getWeights(day, tmp, true); 
                    double y_int = 0.0;
                    for(size_t m=0; m<i; ++m) y_int += w[m] * tmp[m].y;
                    
                    double df_k = std::exp(y_int);
                    pv_past += (180.0 / 360.0) * df_k;

                    for(size_t j=1; j<i; ++j) {
                        double dy_dpj = 0.0;
                        for(size_t m=1; m<i; ++m) dy_dpj += w[m] * J[m][j];
                        dPV_dp[j] += (180.0 / 360.0) * df_k * dy_dpj;
                    }
                }
                double p_i = (1.0 - df_i) / (pv_past + dt_i * df_i);
                for (size_t j = 1; j < i; ++j) J[i][j] = (-p_i / (1.0 - p_i * pv_past)) * dPV_dp[j];
                J[i][i] = -(pv_past + dt_i) / (df_i * std::pow(1.0 + p_i * dt_i, 2));
            }
        }
        std::vector<double> risks(N - 1, 0.0);
        for (size_t j = 1; j < N; ++j) {
            for (size_t i = j; i < N; ++i) risks[j-1] += dV_dy[i] * J[i][j];
        }
        return risks;
    }
};

// =========================================================
// 5. DATA PARSING
// =========================================================
MarketInput readMarketData(const std::string& filename) {
    MarketInput result;
    std::ifstream file(filename);
    std::string line;
    if (!file.is_open()) throw std::runtime_error("Could not open file: " + filename);

    std::getline(file, line);
    if (line.size() >= 3 && line[0] == '\xEF' && line[1] == '\xBB' && line[2] == '\xBF') line.erase(0, 3);

    std::stringstream first_line(line);
    std::string count_str;
    std::getline(first_line, count_str, ',');
    count_str.erase(count_str.find_last_not_of(" \t\r\n") + 1);

    int num_rows = count_str.empty() ? 0 : std::stoi(count_str);

    for (int i = 0; i < num_rows; ++i) {
        std::getline(file, line);
        if (line.empty() || line == "\r") { i--; continue; }
        std::stringstream ss(line);
        MarketQuote quote;
        std::string temp;

        std::getline(ss, quote.maturity, ',');
        std::getline(ss, temp, ',');
        temp.erase(temp.find_last_not_of(" \t\r\n") + 1); 
        if (!temp.empty()) quote.cash_rate = std::stod(temp) / 100.0;
        std::getline(ss, temp, ',');
        temp.erase(temp.find_last_not_of(" \t\r\n") + 1); 
        if (!temp.empty()) quote.swap_rate = std::stod(temp) / 100.0;
        result.quotes.push_back(quote);
    }

    if (std::getline(file, line)) {
        line.erase(line.find_last_not_of(" \t\r\n") + 1); 
        std::stringstream ss(line);
        std::string target_str;
        std::getline(ss, target_str, ','); 
        result.target_day = target_str.empty() ? 0.0 : std::stod(target_str);
    }

    if (std::getline(file, line)) {
        line.erase(line.find_last_not_of(" \t\r\n") + 1); 
        std::stringstream ss(line);
        std::string temp;
        if (std::getline(ss, temp, ',')) result.new_swap.fixed_rate = std::stod(temp) / 100.0;
        if (std::getline(ss, temp, ',')) result.new_swap.maturity_days = DateUtils::parseMaturityToDays(temp);
        if (std::getline(ss, temp, ',')) result.new_swap.fixed_freq_days = DateUtils::parseMaturityToDays(temp);
        if (std::getline(ss, temp, ',')) result.new_swap.float_freq_days = DateUtils::parseMaturityToDays(temp);
    }
    return result;
}

// =========================================================
// 6. MAIN EXECUTION
// =========================================================
int main() {
    try {
        // --- 1. Load Data ---
        MarketInput input_data = readMarketData("Input.csv");
        
        LinearInterpolator lin_chip;
        AveragedQuadraticInterpolator aq_chip;

        std::vector<Point> cash_dots, swap_dots;
        DiscountCurve temp_swap(std::make_unique<LinearInterpolator>()); 

        for (const auto& q : input_data.quotes) {
            int days = DateUtils::parseMaturityToDays(q.maturity);
            double cash_df = 1.0 / (1.0 + (q.cash_rate * (days / 360.0)));
            cash_dots.push_back({static_cast<double>(days), std::log(cash_df)});

            double swap_df = (days <= 180) ? (1.0 / (1.0 + (q.swap_rate * (days / 360.0)))) : SwapBootstrapper::solveForDiscountFactor(temp_swap, days, q.swap_rate);
            swap_dots.push_back({static_cast<double>(days), std::log(swap_df)});
            temp_swap.addPoint(days, std::log(swap_df)); 
        }

        auto sortByDay = [](const Point& a, const Point& b) { return a.x < b.x; };
        std::sort(cash_dots.begin(), cash_dots.end(), sortByDay);
        std::sort(swap_dots.begin(), swap_dots.end(), sortByDay);

        // --- 2. Build Final Curves ---
        DiscountCurve c_lin(std::make_unique<LinearInterpolator>());
        DiscountCurve c_aq(std::make_unique<AveragedQuadraticInterpolator>());
        DiscountCurve s_lin(std::make_unique<LinearInterpolator>());
        DiscountCurve s_aq(std::make_unique<AveragedQuadraticInterpolator>());

        for (const auto& pt : cash_dots) { c_lin.addPoint(pt.x, pt.y); c_aq.addPoint(pt.x, pt.y); }
        for (const auto& pt : swap_dots) { s_lin.addPoint(pt.x, pt.y); s_aq.addPoint(pt.x, pt.y); }

        // --- 3. Compute Data ---
        double mat = input_data.new_swap.maturity_days;
        double rate = input_data.new_swap.fixed_rate;
        double fix_f = input_data.new_swap.fixed_freq_days;
        double flt_f = input_data.new_swap.float_freq_days;
        double notional = 100.0; 

        double q1_cl = std::exp(lin_chip.interpolate(input_data.target_day, cash_dots));
        double q1_ca = std::exp(aq_chip.interpolate(input_data.target_day, cash_dots));
        double q1_sl = std::exp(lin_chip.interpolate(input_data.target_day, swap_dots));
        double q1_sa = std::exp(aq_chip.interpolate(input_data.target_day, swap_dots));

        double pv_cl = SwapPricer::calculateSwapPV(c_lin, mat, rate, fix_f, flt_f, notional);
        double pv_ca = SwapPricer::calculateSwapPV(c_aq, mat, rate, fix_f, flt_f, notional);
        double pv_sl = SwapPricer::calculateSwapPV(s_lin, mat, rate, fix_f, flt_f, notional);
        double pv_sa = SwapPricer::calculateSwapPV(s_aq, mat, rate, fix_f, flt_f, notional);

        double pr_cl = SwapPricer::calculateParSwapRate(c_lin, mat, fix_f, flt_f) * 100.0;
        double pr_ca = SwapPricer::calculateParSwapRate(c_aq, mat, fix_f, flt_f) * 100.0;
        double pr_sl = SwapPricer::calculateParSwapRate(s_lin, mat, fix_f, flt_f) * 100.0;
        double pr_sa = SwapPricer::calculateParSwapRate(s_aq, mat, fix_f, flt_f) * 100.0;

        auto r_cl = RiskCalculator::calcCashRisks(c_lin, cash_dots, mat, rate, fix_f, flt_f, notional, true);
        auto r_ca = RiskCalculator::calcCashRisks(c_aq, cash_dots, mat, rate, fix_f, flt_f, notional, false);
        auto r_sl = RiskCalculator::calcSwapRisks(s_lin, swap_dots, mat, rate, fix_f, flt_f, notional, true);
        auto r_sa = RiskCalculator::calcSwapRisks(s_aq, swap_dots, mat, rate, fix_f, flt_f, notional, false);

        // =========================================================
        // --- Generate CurvePlotData.csv for Python Graphing ---
        // =========================================================
        std::ofstream plot_file("CurvePlotData.csv");
        plot_file << "Day,Cash_Linear,Cash_AQ,Swap_Linear,Swap_AQ\n";
        for (double d = 0; d <= 14400; d += 180) {
            plot_file << d << "," 
                      << std::exp(lin_chip.interpolate(d, cash_dots)) << "," 
                      << std::exp(aq_chip.interpolate(d, cash_dots)) << "," 
                      << std::exp(lin_chip.interpolate(d, swap_dots)) << "," 
                      << std::exp(aq_chip.interpolate(d, swap_dots)) << "\n";
        }
        plot_file.close();
        std::cout << "SUCCESS: CurvePlotData.csv generated for Python!\n";

        // --- 4. Write Output.csv ---
        std::ofstream out("Output.csv");
        out << std::fixed << std::setprecision(6);

        out << q1_cl << "," << q1_ca << "," << q1_sl << "," << q1_sa << "\n";
        out << pv_cl << "," << pv_ca << "," << pv_sl << "," << pv_sa << "\n";
        out << pr_cl << "," << pr_ca << "," << pr_sl << "," << pr_sa << "\n";

        for(size_t i = 0; i < r_cl.size(); ++i) {
            out << r_cl[i] << "," << r_ca[i] << "," << r_sl[i] << "," << r_sa[i] << "\n";
        }
        out.close();

        std::cout << "SUCCESS: Output.csv has been fully generated!\n";

    } catch (const std::exception& e) {
        std::cerr << "SYSTEM ERROR: " << e.what() << "\n";
    }
    return 0;
}